#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: storing big files separately (Git LFS) and the reservations that keep two people
// from painting over each other's work.

#include "core/errors/UserFacingError.h"

#include "core/errors/ErrorCatalog.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/parsing/LockParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

QString attributesFile()
{
    return QStringLiteral(".gitattributes");
}

// The shared list of big file types as it is on disk right now. Missing file = nothing is stored
// separately, which is the normal state of a new project.
QByteArray readAttributes(const QString &root)
{
    QFile file(PathUtils::absolutePath(root, attributesFile()));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

UserFacingError lfsMissing()
{
    const ErrorEntry *entry = ErrorCatalog::find(QStringLiteral("GE-422"));
    Q_ASSERT(entry);
    return ErrorCatalog::toError(*entry);
}

} // namespace

// ---- Which kinds of file are stored separately ----

GitOperation *GitService::loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult)
{
    const QString description = L(QStringLiteral("operation.checkingBigFileSetup"));
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForBigFiles"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto setup = std::make_shared<LargeFileSetup>();

    // Not installed is an answer, not a failure: the window says so instead of showing an error.
    const GitCommand version{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
    operation->addCommand(version, [setup](ScriptedGitOperation &, const GitResult &result) {
        setup->available = result.succeeded();
    });
    operation->addAction([root, setup, onResult](ScriptedGitOperation &) {
        setup->trackedPatterns = LargeFileTypes::trackedPatterns(readAttributes(root));
        onResult(*setup);
    });
    return enqueue(operation);
}

GitOperation *GitService::setLargeFileTypes(const QStringList &patterns, const QStringList &stopTracking)
{
    const QString description = L(QStringLiteral("operation.settingUpBigFiles"));
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForBigFiles"))));
    }
    if (const std::optional<UserFacingError> blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeBigFileSetup"))));
    }
    if (patterns.isEmpty() && stopTracking.isEmpty()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noBigFileKindsTicked"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    // 1. Without Git LFS the files would quietly be stored whole, so stop before anything changes.
    const GitCommand version{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
    operation->addCommand(version, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(lfsMissing());
    });

    // 2. Whose snapshot this will be.
    addIdentityCheckSteps(*operation, root);

    // 3. Teach this copy of the project to hand those files to Git LFS (only touches .git/config).
    operation->addCommand(writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("install"),
                                              QStringLiteral("--local")}));

    // 4-5. Write the shared list and save it as its own snapshot.
    addLargeFileTypeSteps(*operation, root, patterns, stopTracking);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::saveLargeFileList(const QByteArray &contents)
{
    const QString description = L(QStringLiteral("operation.settingUpBigFiles"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForBigFiles"))));
    if (const std::optional<UserFacingError> blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeBigFileSetup"))));
    const QString root = m_state->root();
    if (contents == readAttributes(root))
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_leftOutListSame"))));

    auto *operation = newOperation(description);
    // Only a list that stores something alongside needs Git LFS; one that stops doing so must still save.
    if (!LargeFileTypes::trackedPatterns(contents).isEmpty()) {
        const GitCommand version{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
        operation->addCommand(version, [](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded())
                self.failWith(lfsMissing());
        });
        addIdentityCheckSteps(*operation, root);
        operation->addCommand(writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")}));
    } else {
        addIdentityCheckSteps(*operation, root);
    }
    addLargeFileListSteps(*operation, root, [contents](const QByteArray &) { return contents; },
                          L(QStringLiteral("snapshotMessage.bigFileListEdited")));
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addLargeFileTypeSteps(ScriptedGitOperation &operation, const QString &root,
                                       const QStringList &add, const QStringList &remove)
{
    // Lines GitEase didn't write are kept as they are.
    addLargeFileListSteps(operation, root,
                          [add, remove](const QByteArray &before) { return LargeFileTypes::updated(before, add, remove); }, QString());
}

void GitService::addLargeFileListSteps(ScriptedGitOperation &operation, const QString &root,
                                       std::function<QByteArray(const QByteArray &)> change, const QString &message)
{
    // Write the list everyone shares.
    operation.addAction([root, change](ScriptedGitOperation &self) {
        const QByteArray before = readAttributes(root);
        const QByteArray after = change(before);
        if (after == before)
            return; // already set up this way; the next steps notice there is nothing to save

        QFile file(PathUtils::absolutePath(root, attributesFile()));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(after) < 0) {
            self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_bigFileListNotSaved"), {}, file.errorString()));
            return;
        }
        file.close();
    });

    // Save it, so everyone gets the same setup with the next sync. A separate list of staged files holds
    // only this change; it goes into the latest snapshot while that one is on this computer only.
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();
    const QString indexPath = QDir(m_state->localFolder()).filePath(QStringLiteral("big-file-index"));
    const QMap<QString, QString> separateIndex{{QStringLiteral("GIT_INDEX_FILE"), indexPath}};
    operation.addAction([indexPath](ScriptedGitOperation &) {
        QDir().mkpath(QFileInfo(indexPath).path());
        QFile::remove(indexPath);
    });
    GitCommand readTree = writeCommand(root, hasSnapshot ? QStringList{QStringLiteral("read-tree"), QStringLiteral("HEAD")}
                                                         : QStringList{QStringLiteral("read-tree"), QStringLiteral("--empty")});
    readTree.extraEnvironment.insert(separateIndex);
    operation.addCommand(readTree);
    GitCommand addList = addOwnFilesCommand(root, {attributesFile()});
    addList.extraEnvironment.insert(separateIndex);
    operation.addCommand(addList);

    // `diff --cached --quiet` leaves with 1 when there is something to save, 0 when there isn't.
    auto hasChange = std::make_shared<bool>(!hasSnapshot);
    if (hasSnapshot) {
        GitCommand staged = writeCommand(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"),
                                                QStringLiteral("HEAD"), QStringLiteral("--"), attributesFile()});
        staged.extraEnvironment.insert(separateIndex);
        operation.addCommand(staged, [hasChange](ScriptedGitOperation &, const GitResult &result) {
            *hasChange = result.started && !result.crashed && result.exitCode == 1;
        });
    }

    operation.addAction([this, root, hasChange, message, separateIndex, indexPath](ScriptedGitOperation &self) {
        if (*hasChange) {
            const QString summary = LargeFileTypes::summarize(LargeFileTypes::trackedPatterns(readAttributes(root)));
            const QString named = summary.isEmpty()
                ? L(QStringLiteral("snapshotMessage.bigFileSetup"))
                : L(QStringLiteral("snapshotMessage.bigFileSetupFor"), {{QStringLiteral("kinds"), summary}});
            addSaveIntoLatestSteps(self, root, message.isEmpty() ? named : message, separateIndex);
            self.addCommand(addOwnFilesCommand(root, {attributesFile()}));
        }
        // Without a change it is already set up this way; nothing is saved and nothing is lost.
        self.addAction([indexPath](ScriptedGitOperation &) { QFile::remove(indexPath); });
    });
}

// ---- The rescue when a file turns out to be too big ----

// The online service refuses a file above 100 MB in a normal snapshot. By the time it says so, the
// file already sits inside snapshots on this computer, so turning the setting on isn't enough: the
// copies inside those snapshots have to be converted too. `git lfs migrate import` does exactly that,
// and by itself only touches snapshots that exist nowhere else - anything already online is left
// alone, so nothing anybody else has is rewritten and no forced upload is ever needed.
GitOperation *GitService::storeBigFilesSeparately(const QStringList &add, const QStringList &convert)
{
    const QString description = L(QStringLiteral("operation.storingBigFiles"));
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForBigFiles"))));
    }
    if (const std::optional<UserFacingError> blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const std::optional<UserFacingError> blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeBigFileRescue"))));
    }
    if (convert.isEmpty()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noBigFileKindsTicked"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = currentVersionForKeeping();

    // 1. Without Git LFS none of this is possible, so stop before anything changes.
    const GitCommand lfsVersion{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
    operation->addCommand(lfsVersion, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(lfsMissing());
    });

    // 2. Whose snapshot the setup will be.
    addIdentityCheckSteps(*operation, root);

    // 3. Converting needs the project folder to match the newest snapshot; unsaved work is kept and
    //    comes back at the end.
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("big-files"), version);

    // 4. A pointer to exactly what was there before, in case the person wants it back.
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QString backupRef = QStringLiteral("refs/gitease/before-bigfiles/%1-%2").arg(stamp, version);
    operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), backupRef, QStringLiteral("HEAD")}));

    // 5. Teach this copy of the project to hand those files to Git LFS.
    operation->addCommand(writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("install"),
                                              QStringLiteral("--local")}));

    // 6. Convert the copies inside the snapshots nobody has uploaded yet. Without --everything or a
    //    branch list, git lfs migrate only rewrites this version's snapshots that are on no remote.
    GitCommand migrate = writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("migrate"), QStringLiteral("import"),
                                             QStringLiteral("--yes"),
                                             QStringLiteral("--include=") + convert.join(QLatin1Char(','))});
    migrate.reportProgress = true;
    operation->addCommand(migrate, [this, root, version, migrate](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        const UserFacingError error = GitErrorTranslator::translate(migrate, result);
        addAutoBringBackSteps(self, root, version, true); // the snapshots may have moved underneath it
        addStatusSteps(self);
        self.addAction([error](ScriptedGitOperation &step) { step.failWith(error); });
    });

    // 7. Put the real files back in the folder. Converting leaves the short pointers behind in the
    //    project folder, and the person must never see their artwork turn into a line of text.
    operation->addCommand(writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("checkout")}),
                          [](ScriptedGitOperation &, const GitResult &) {});

    // 8. Write the shared list, so the same files stay stored separately from now on. Usually a
    //    no-op: migrate has already written the patterns it converted.
    addLargeFileTypeSteps(*operation, root, add, {});

    // 9. Give the unsaved work back. The snapshots were rewritten, so the base it was taken from moved.
    addAutoBringBackSteps(*operation, root, version, true);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Reserving a file ----

void GitService::addLockSteps(ScriptedGitOperation &operation, const QString &root)
{
    operation.addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            return; // a different project was opened meanwhile
        // Any file can be reserved, big-file kinds or not: only a project that is not online has none.
        if (!m_state->status().hasOnlineCopy()) {
            m_state->setLocks({});
            return;
        }

        auto locks = std::make_shared<QList<FileLock>>();
        auto answered = std::make_shared<bool>(false);

        // --verify also says which reservations are the user's own.
        const GitCommand verify{{QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--verify"),
                                 QStringLiteral("--json")},
                                root};
        self.addCommand(verify, [locks, answered](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return; // offline, no lock server, or an old git-lfs: the next step tries the plain list
            if (const std::optional<QList<FileLock>> parsed = parseLocks(result.standardOutput)) {
                *locks = *parsed;
                *answered = true;
            }
        });

        // Older lock servers don't know --verify; then GitEase tells the user's own reservations
        // apart by the name they are signed in with.
        self.addAction([this, root, locks, answered](ScriptedGitOperation &step) {
            if (*answered)
                return;
            const QString account = m_onlineAccount;
            const GitCommand plain{{QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--json")}, root};
            step.addCommand(plain, [locks, account](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                std::optional<QList<FileLock>> parsed = parseLocks(result.standardOutput);
                if (!parsed)
                    return;
                for (FileLock &lock : *parsed)
                    lock.mine = !account.isEmpty() && lock.owner.compare(account, Qt::CaseInsensitive) == 0;
                *locks = *parsed;
            });
        });

        self.addAction([this, root, locks](ScriptedGitOperation &) {
            if (m_state->root() == root)
                m_state->setLocks(*locks);
        });
    });
}

GitOperation *GitService::refreshLocks()
{
    auto *operation = newOperation(L(QStringLiteral("operation.checkingReservations")));
    if (!m_state->isOpen()) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    addLockSteps(*operation, m_state->root());
    return enqueue(operation);
}

GitOperation *GitService::lockFile(const QString &path)
{
    const QString description = L(QStringLiteral("operation.reservingFile"), {{QStringLiteral("file"), path}});
    if (const std::optional<UserFacingError> blocked = blockedBeforeReserving())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("lock")}, path));
    addLockSteps(*operation, root);
    return enqueue(operation);
}

GitOperation *GitService::unlockFile(const QString &path)
{
    const QString description = L(QStringLiteral("operation.givingFileBack"), {{QStringLiteral("file"), path}});
    if (const std::optional<UserFacingError> blocked = blockedBeforeReserving())
        return enqueue(blockedOperation(description, *blocked));

    const FileLock *lock = lockFor(m_state->locks(), path);
    if (lock && !lock->mine) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_reservedBySomeoneElse"), {{QStringLiteral("person"), lock->owner}})));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    // Never forced: a reservation somebody else holds stays where it is.
    operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("unlock")}, path));
    addLockSteps(*operation, root);
    return enqueue(operation);
}

std::optional<UserFacingError> GitService::blockedBeforeReserving() const
{
    if (!m_state->isOpen()) {
        return blocked(QStringLiteral("guard_openProjectToReserve"));
    }
    if (!m_state->status().hasOnlineCopy()) {
        return blocked(QStringLiteral("guard_onlineBeforeReserving"));
    }
    return std::nullopt;
}

} // namespace gitease::core
