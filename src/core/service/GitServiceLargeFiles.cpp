#include "core/service/GitService.h"
#include "core/coordination/AutoReserve.h"
#include "core/coordination/ReadOnlyGuard.h"
#include "core/local/SharedRecords.h"
#include "core/i18n/Localization.h"
// GitService: storing big files separately (Git LFS) and the reservations that keep two people
// from painting over each other's work.

#include "core/errors/UserFacingError.h"

#include "core/errors/ErrorCatalog.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/lfs/BigFileStore.h"
#include "core/log/Log.h"
#include "core/lfs/BigFilesAhead.h"
#include "core/lfs/LfsPointer.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/parsing/LockParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDirIterator>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <memory>
#include <utility>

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

// The reservations GitEase took by itself (docs/17 TA-3), kept in this computer's own folder.
QString autoReservedPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QString(AutoReserve::kRecordFile));
}

QStringList readAutoReserved(const QString &localFolder)
{
    QFile file(autoReservedPath(localFolder));
    return file.open(QIODevice::ReadOnly) ? AutoReserve::readRecord(file.readAll()) : QStringList{};
}

void writeAutoReserved(const QString &localFolder, const QStringList &paths)
{
    if (localFolder.isEmpty())
        return;
    if (paths.isEmpty()) {
        QFile::remove(autoReservedPath(localFolder));
        return;
    }
    QDir().mkpath(localFolder);
    QFile file(autoReservedPath(localFolder));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(AutoReserve::record(paths));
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
            m_locksReadFor.clear();
            ReadOnlyGuard::apply(root, m_state->localFolder(), {}, false); // nobody can hold a file here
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
            step.addCommand(plain, [locks, answered, account](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                std::optional<QList<FileLock>> parsed = parseLocks(result.standardOutput);
                if (!parsed)
                    return;
                for (FileLock &lock : *parsed)
                    lock.mine = !account.isEmpty() && lock.owner.compare(account, Qt::CaseInsensitive) == 0;
                *locks = *parsed;
                *answered = true;
            });
        });

        self.addAction([this, root, locks, answered](ScriptedGitOperation &) {
            if (m_state->root() != root)
                return;
            m_state->setLocks(*locks);
            // Only a list the server gave: offline, the files stay as they are (docs/17 TA-4).
            if (*answered) {
                m_locksReadFor = root;
                ReadOnlyGuard::apply(root, m_state->localFolder(), *locks, true);
            }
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

    m_autoTried.insert(path); // given back by hand: not reserved again by itself while it stays changed
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    // Never forced: a reservation somebody else holds stays where it is.
    operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("unlock")}, path));
    addLockSteps(*operation, root);
    return enqueue(operation);
}

GitOperation *GitService::reserveChangedFiles()
{
    auto *operation = newOperation(L(QStringLiteral("operation.reservingChanged")));
    operation->setBackground(true);
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasOnlineCopy() || status.isVisiting() || status.needsDecisions() || m_autoReserving) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    const QString localFolder = m_state->localFolder();
    // A file that stopped being changed may be tried again the next time it changes.
    QSet<QString> changed;
    for (const FileChange &file : status.files) {
        changed.insert(file.path);
        if (!file.originalPath.isEmpty())
            changed.insert(file.originalPath);
    }
    m_autoTried.intersect(changed);

    QFile config(SharedRecords::settingsFile(root, QStringLiteral("config.json")));
    const ProjectConfig::AutoReserve settings = ProjectConfig::autoReserve(config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray());
    const QStringList paths = AutoReserve::toReserve(status.files, LargeFileTypes::trackedPatterns(readAttributes(root)), settings,
                                                     status.versionName, m_state->locks(), m_autoTried);
    if (paths.isEmpty()) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    for (const QString &path : paths)
        m_autoTried.insert(path); // once: a file someone else holds isn't asked for again and again

    auto taken = std::make_shared<QStringList>();
    for (const QString &path : paths) {
        // Quiet: a file somebody else holds shows in the reservations read next, not as a problem.
        operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("lock")}, path),
                              [taken, path](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                taken->append(path);
        });
    }
    operation->addAction([localFolder, taken](ScriptedGitOperation &) {
        if (taken->isEmpty())
            return;
        QStringList record = readAutoReserved(localFolder);
        for (const QString &path : std::as_const(*taken)) {
            if (!record.contains(path))
                record.append(path);
        }
        writeAutoReserved(localFolder, record);
    });
    addLockSteps(*operation, root);
    m_autoReserving = operation;
    connect(operation, &GitOperation::finished, this, [this, operation] {
        if (m_autoReserving == operation)
            m_autoReserving = nullptr;
    });
    return enqueue(operation);
}

GitOperation *GitService::giveBackAutoReserved()
{
    auto *operation = newOperation(L(QStringLiteral("operation.givingBackAutoReserved")));
    operation->setBackground(true);
    if (!m_state->isOpen() || !m_state->status().hasOnlineCopy()
        || readAutoReserved(m_state->localFolder()).isEmpty()) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    const QString localFolder = m_state->localFolder();
    addLockSteps(*operation, root); // who holds what right now
    operation->addAction([this, root, localFolder](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            return;
        auto held = std::make_shared<QStringList>(AutoReserve::stillHeld(readAutoReserved(localFolder), m_state->locks()));
        const QStringList giveBack = AutoReserve::toGiveBack(*held, m_state->locks(), m_state->status().files);
        for (const QString &path : giveBack) {
            // Never forced: only this person's own reservation is given back.
            self.addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("unlock")}, path),
                            [held, path](ScriptedGitOperation &, const GitResult &result) {
                if (result.succeeded())
                    held->removeAll(path);
            });
        }
        self.addAction([localFolder, held](ScriptedGitOperation &) { writeAutoReserved(localFolder, *held); });
        if (!giveBack.isEmpty())
            addLockSteps(self, root);
    });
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

// ---- Downloading big files ahead of time (docs/17 TA-1) ----

GitOperation *GitService::downloadBigFilesAhead(qint64 maxFileBytes,
                                                std::function<void(const AheadPlan &, const QStringList &)> onStart)
{
    auto *operation = newOperation(L(QStringLiteral("operation.downloadingAhead")));
    operation->setBackground(true);
    if (m_ahead) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        m_aheadQueue->enqueue(operation);
        return operation;
    }
    m_ahead = operation;
    connect(operation, &GitOperation::finished, this, [this, operation] {
        if (m_ahead == operation)
            m_ahead = nullptr;
    });

    struct Found {
        QString tip;
        QHash<QString, QStringList> blobs;
        QStringList small;
        QList<AheadFile> files;
        AheadPlan plan;
    };
    auto found = std::make_shared<Found>();
    // Nothing to get for this online snapshot: don't look again until a newer one comes.
    const auto nothingToGet = [this, found](ScriptedGitOperation &self) {
        m_aheadTip = found->tip;
        self.finishEarly();
    };

    operation->addAction([this, found, nothingToGet, maxFileBytes, onStart](ScriptedGitOperation &self) {
        const QString online = onlineRefForCurrentVersion();
        if (!m_state->isOpen() || online.isEmpty() || m_state->status().needsDecisions()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();

        const GitCommand tipOf{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"),
                                online + QStringLiteral("^{commit}")}, root};
        self.addCommand(tipOf, [this, found](ScriptedGitOperation &op, const GitResult &result) {
            found->tip = firstLine(result.standardOutput);
            if (!result.succeeded() || found->tip.isEmpty() || found->tip == m_aheadTip)
                op.finishEarly();
        });

        // The files the online snapshot has that differ from here, and which of them are pointers.
        self.addAction([root, found, nothingToGet](ScriptedGitOperation &op) {
            const GitCommand changed{{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"),
                                      QStringLiteral("--no-renames"), QStringLiteral("HEAD"), found->tip}, root};
            op.addCommand(changed, [found, nothingToGet](ScriptedGitOperation &next, const GitResult &diff) {
                if (!diff.succeeded()) {
                    next.finishEarly();
                    return;
                }
                found->blobs = BigFilesAhead::changedBlobs(diff.standardOutput);
                if (found->blobs.isEmpty())
                    nothingToGet(next);
            });
        });
        self.addAction([root, found, nothingToGet](ScriptedGitOperation &op) {
            GitCommand sizes{{QStringLiteral("cat-file"), QStringLiteral("--batch-check")}, root};
            for (auto it = found->blobs.cbegin(); it != found->blobs.cend(); ++it)
                sizes.standardInput += it.key().toLatin1() + '\n';
            op.addCommand(sizes, [found, nothingToGet](ScriptedGitOperation &next, const GitResult &checked) {
                if (checked.succeeded())
                    found->small = BigFilesAhead::pointerSized(checked.standardOutput);
                if (found->small.isEmpty())
                    nothingToGet(next);
            });
        });
        self.addAction([root, found, nothingToGet](ScriptedGitOperation &op) {
            GitCommand read{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
            for (const QString &id : found->small)
                read.standardInput += id.toLatin1() + '\n';
            op.addCommand(read, [found, nothingToGet](ScriptedGitOperation &next, const GitResult &contents) {
                if (!contents.succeeded()) {
                    next.finishEarly();
                    return;
                }
                found->files = BigFilesAhead::pointers(contents.standardOutput, found->blobs);
                if (found->files.isEmpty())
                    nothingToGet(next);
            });
        });

        // Which of them this computer has already, and so what to get.
        const GitCommand store{{QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir")}, root};
        self.addCommand(store, [root, found, nothingToGet, maxFileBytes](ScriptedGitOperation &op, const GitResult &dir) {
            if (!dir.succeeded()) {
                op.finishEarly();
                return;
            }
            const QString folder = QDir(root).absoluteFilePath(firstLine(dir.standardOutput));
            for (AheadFile &file : found->files)
                file.present = QFileInfo::exists(lfsObjectPath(folder, file.id));
            found->plan = BigFilesAhead::plan(found->files, maxFileBytes);
            if (found->plan.isEmpty())
                nothingToGet(op);
        });

        // Whose snapshots they come from, for the words beside the progress line.
        self.addAction([this, root, found, onStart](ScriptedGitOperation &op) {
            const GitCommand who{{QStringLiteral("log"), QStringLiteral("--format=%aN%x00"),
                                  QStringLiteral("HEAD..") + found->tip}, root};
            op.addCommand(who, [found, onStart](ScriptedGitOperation &, const GitResult &log) {
                if (onStart)
                    onStart(found->plan, log.succeeded() ? BigFilesAhead::people(log.standardOutput) : QStringList());
            });
            QStringList arguments{QStringLiteral("lfs"), QStringLiteral("fetch")};
            if (!found->plan.exclude.isEmpty())
                arguments.append(QStringLiteral("--exclude=") + found->plan.exclude.join(QLatin1Char(',')));
            arguments << server() << found->tip;
            GitCommand fetch{arguments, root};
            fetch.lowPriority = true;
            fetch.reportProgress = true;
            fetch.extraEnvironment.insert(QStringLiteral("GIT_LFS_FORCE_PROGRESS"), QStringLiteral("1"));
            op.addCommand(fetch, [this, found](ScriptedGitOperation &next, const GitResult &result) {
                if (result.succeeded())
                    m_aheadTip = found->tip;
                else if (!next.wasCancelled())
                    next.failWith(GitCommand{{QStringLiteral("lfs"), QStringLiteral("fetch")}}, result);
            });
        });
    });
    m_aheadQueue->enqueue(operation);
    return operation;
}

// ---- Clearing older big files (docs/17 TA-2) ----

namespace {

/// The file that remembers when this computer last cleared the project's older big files.
QString clearedStampPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("big-files-cleared"));
}

QDateTime lastCleared(const QString &localFolder)
{
    QFile file(clearedStampPath(localFolder));
    if (localFolder.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    return QDateTime::fromString(QString::fromLatin1(file.readAll()).trimmed(), Qt::ISODate);
}

void rememberCleared(const QString &localFolder, const QDateTime &when)
{
    if (localFolder.isEmpty())
        return;
    QDir().mkpath(localFolder);
    QFile file(clearedStampPath(localFolder));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(when.toString(Qt::ISODate).toLatin1());
}

/// Every file in the big-file store under `gitCommonDir`, by id, with its size.
QHash<QString, qint64> storedBigFiles(const QString &gitCommonDir)
{
    QHash<QString, qint64> sizes;
    QDirIterator it(QDir(gitCommonDir).filePath(QStringLiteral("lfs/objects")), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        if (info.fileName().size() == 64 && lfsObjectPath(gitCommonDir, info.fileName()) == QDir::cleanPath(info.filePath()))
            sizes.insert(info.fileName(), info.size());
    }
    return sizes;
}

/// Steps that read which of `objects` are big-file pointers and add the ids they name to `into`.
void addPointerSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QStringList> objects,
                     std::shared_ptr<QSet<QString>> into)
{
    operation.addAction([root, objects, into](ScriptedGitOperation &self) {
        if (objects->isEmpty())
            return;
        GitCommand sizes{{QStringLiteral("cat-file"), QStringLiteral("--batch-check")}, root};
        for (const QString &id : std::as_const(*objects))
            sizes.standardInput += id.toLatin1() + '\n';
        self.addCommand(sizes, [root, sizes, into](ScriptedGitOperation &next, const GitResult &checked) {
            if (!checked.succeeded()) {
                next.failWith(sizes, checked);
                return;
            }
            const QStringList small = BigFilesAhead::pointerSized(checked.standardOutput);
            if (small.isEmpty())
                return;
            GitCommand read{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
            QHash<QString, QStringList> blobs;
            for (const QString &id : small) {
                read.standardInput += id.toLatin1() + '\n';
                blobs.insert(id, {id});
            }
            next.addCommand(read, [read, blobs, into](ScriptedGitOperation &last, const GitResult &contents) {
                if (!contents.succeeded()) {
                    last.failWith(read, contents);
                    return;
                }
                for (const AheadFile &file : BigFilesAhead::pointers(contents.standardOutput, blobs))
                    into->insert(file.id);
            });
        });
    });
}

/// A `git rev-list --objects` that lists only small blobs (pointers) besides commits and trees.
GitCommand pointerObjects(const QString &root, const QStringList &arguments, const QByteArray &input = {})
{
    GitCommand command{QStringList{QStringLiteral("rev-list"), QStringLiteral("--objects"), QStringLiteral("--no-object-names"),
                                   QStringLiteral("--filter=blob:limit=%1").arg(BigFilesAhead::kPointerMaxBytes + 1)} + arguments,
                       root, input};
    command.lowPriority = true;
    return command;
}

} // namespace

GitOperation *GitService::loadBigFileSpace(int keepDays, std::function<void(const BigFileSpace &)> onResult)
{
    return bigFileStoreOperation(keepDays, false, false, std::move(onResult));
}

GitOperation *GitService::clearOldBigFiles(int keepDays, bool onlyWhenDue, std::function<void(const BigFileSpace &)> onResult)
{
    return bigFileStoreOperation(keepDays, true, onlyWhenDue, std::move(onResult));
}

GitOperation *GitService::bigFileStoreOperation(int keepDays, bool clear, bool onlyWhenDue,
                                                std::function<void(const BigFileSpace &)> onResult)
{
    auto *operation = newOperation(L(clear ? QStringLiteral("operation.clearingBigFiles") : QStringLiteral("operation.measuringBigFiles")));
    operation->setBackground(onlyWhenDue || !clear);

    struct Found {
        QString store;
        QHash<QString, qint64> sizes;
        BigFileSpace space;
    };
    auto found = std::make_shared<Found>();
    auto ownObjects = std::make_shared<QStringList>();
    auto keepObjects = std::make_shared<QStringList>();
    auto uploadedObjects = std::make_shared<QStringList>();
    auto ownWork = std::make_shared<QSet<QString>>();
    auto keep = std::make_shared<QSet<QString>>();
    auto uploaded = std::make_shared<QSet<QString>>();
    const auto report = [found, onResult](ScriptedGitOperation &self) {
        if (onResult)
            onResult(found->space);
        self.finishEarly();
    };

    operation->addAction([=, this](ScriptedGitOperation &self) {
        const QString localFolder = m_state->localFolder();
        found->space.lastCleared = lastCleared(localFolder);
        if (!m_state->isOpen() || (onlyWhenDue && !BigFileStore::isDue(true, found->space.lastCleared, QDateTime::currentDateTime()))) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        const QString remote = server();
        found->space.available = m_state->status().hasOnlineCopy();
        const auto failed = [](ScriptedGitOperation &op, const GitCommand &command, const GitResult &result) {
            if (!result.succeeded()) {
                op.failWith(command, result);
                return true;
            }
            return false;
        };

        const GitCommand storeOf{{QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir")}, root};
        self.addCommand(storeOf, [=](ScriptedGitOperation &op, const GitResult &dir) {
            if (failed(op, storeOf, dir))
                return;
            found->store = QDir(root).absoluteFilePath(firstLine(dir.standardOutput));
            found->sizes = storedBigFiles(found->store);
            for (auto it = found->sizes.cbegin(); it != found->sizes.cend(); ++it)
                found->space.totalBytes += it.value();
            // An offline project has every big file here alone: nothing may go.
            if (found->sizes.isEmpty() || !found->space.available)
                report(op);
        });

        // Only here: versions not uploaded, what is being looked at, kept work and safety pointers.
        const GitCommand gitEaseRefs{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/gitease/")}, root};
        self.addCommand(gitEaseRefs, [=](ScriptedGitOperation &op, const GitResult &listed) {
            if (failed(op, gitEaseRefs, listed))
                return;
            QByteArray input = "--branches\nHEAD\n";
            for (const QByteArray &ref : listed.standardOutput.split('\n')) {
                const QByteArray name = ref.trimmed();
                if (!name.isEmpty() && !name.startsWith("refs/gitease/shared/") && !name.startsWith("refs/gitease/presence/"))
                    input += name + '\n';
            }
            input += "--not\n--remotes=" + remote.toUtf8() + '\n';
            const GitCommand reachable = pointerObjects(root, {QStringLiteral("--stdin")}, input);
            op.addCommand(reachable, [=](ScriptedGitOperation &next, const GitResult &objects) {
                if (!failed(next, reachable, objects))
                    *ownObjects = BigFileStore::ids(objects.standardOutput);
            });
        });
        addPointerSteps(self, root, ownObjects, ownWork);

        // Stays anyway: the saving list, every version's newest snapshot here and online, and every
        // snapshot of the last `keepDays` days with its parents (the files as they were then).
        const GitCommand index{{QStringLiteral("ls-files"), QStringLiteral("--stage"), QStringLiteral("-z")}, root};
        self.addCommand(index, [=](ScriptedGitOperation &op, const GitResult &listed) {
            if (!failed(op, index, listed))
                *keepObjects += BigFileStore::indexBlobs(listed.standardOutput);
        });
        const GitCommand tips{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/heads/"),
                               QStringLiteral("refs/remotes/"), QStringLiteral("refs/tags/")}, root};
        const QString cutoff = QString::number(QDateTime::currentDateTime().addDays(-std::max(0, keepDays)).toSecsSinceEpoch());
        const GitCommand window{{QStringLiteral("rev-list"), QStringLiteral("--parents"), QStringLiteral("--since=") + cutoff,
                                 QStringLiteral("--branches"), QStringLiteral("--remotes"), QStringLiteral("--tags"), QStringLiteral("HEAD")}, root};
        auto commits = std::make_shared<QStringList>();
        self.addCommand(tips, [=](ScriptedGitOperation &op, const GitResult &listed) {
            if (!failed(op, tips, listed))
                *commits += BigFileStore::ids(listed.standardOutput);
        });
        self.addCommand(window, [=](ScriptedGitOperation &op, const GitResult &listed) {
            if (failed(op, window, listed))
                return;
            *commits += BigFileStore::windowCommits(listed.standardOutput);
            QByteArray input;
            for (const QString &commit : std::as_const(*commits))
                input += commit.toLatin1() + '\n';
            const GitCommand snapshots = pointerObjects(root, {QStringLiteral("--no-walk"), QStringLiteral("--stdin")}, input);
            op.addCommand(snapshots, [=](ScriptedGitOperation &next, const GitResult &objects) {
                if (!failed(next, snapshots, objects))
                    *keepObjects += BigFileStore::ids(objects.standardOutput);
            });
        });
        addPointerSteps(self, root, keepObjects, keep);

        // May go: what the online history names, so the server has it.
        const GitCommand online = pointerObjects(root, {QStringLiteral("--remotes=") + remote});
        self.addCommand(online, [=](ScriptedGitOperation &op, const GitResult &objects) {
            if (!failed(op, online, objects))
                *uploadedObjects = BigFileStore::ids(objects.standardOutput);
        });
        addPointerSteps(self, root, uploadedObjects, uploaded);

        self.addAction([=](ScriptedGitOperation &op) {
            const StoreClearPlan plan = BigFileStore::plan(found->sizes, *uploaded, *keep, *ownWork);
            found->space.keptForWork = plan.kept;
            found->space.clearableFiles = int(plan.remove.size());
            found->space.clearableBytes = plan.bytes;
            if (!clear) {
                report(op);
                return;
            }
            for (const QString &id : plan.remove) {
                if (QFile::remove(lfsObjectPath(found->store, id))) {
                    const qint64 bytes = found->sizes.value(id);
                    found->space.clearedBytes += bytes;
                    found->space.totalBytes -= bytes;
                    found->space.clearableBytes -= bytes;
                    --found->space.clearableFiles;
                }
            }
            const QDateTime now = QDateTime::currentDateTime();
            rememberCleared(localFolder, now);
            found->space.lastCleared = now;
            qCInfo(logBackup).noquote() << "cleared" << found->space.clearedBytes << "bytes of older big files;" << plan.kept
                                        << "kept for work only here";
            report(op);
        });
    });
    return enqueue(operation);
}

} // namespace gitease::core
