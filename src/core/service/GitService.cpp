#include "core/service/GitService.h"

#include "core/coordination/ReadOnlyGuard.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/fs/FileSystemProbe.h"
#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/i18n/Localization.h"
#include "core/local/ActionLog.h"
#include "core/local/GiteaseFolder.h"
#include "core/local/SharedRecords.h"
#include "core/log/Log.h"
#include "core/model/FileLock.h"
#include "core/parsing/LogParser.h"
#include "core/parsing/StatusParser.h"
#include "core/safety/OpenRepairs.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"
#include "platform/IPlatform.h"

#include <QtConcurrent>
#include <QFutureWatcher>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <utility>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

// Beyond this many tracked files, the capital-letter rename check is skipped to stay fast.
constexpr qsizetype kMaxCaseScanFiles = 50000;

// The timeline shows at most this many of the newest snapshots.
constexpr int kMaxTimelineSnapshots = 2000;
/// The Activity section counts at most this many of the newest snapshots.
constexpr int kMaxActivitySnapshots = 50000;
/// The most "New online" snapshots the rail lists; Sync brings in all of them regardless.
constexpr int kMaxIncomingSnapshots = 500;

QStringList outputLines(const QByteArray &output)
{
    QStringList lines = QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    return lines;
}

FolderInspection interpretRevParse(const QString &folder, const GitResult &result)
{
    using Kind = FolderInspection::Kind;
    if (!result.succeeded()) {
        if (result.standardError.contains(QLatin1StringView("not a git repository"), Qt::CaseInsensitive))
            return {Kind::NotRepository, folder, {}};
        return {Kind::Unsupported, folder, {}}; // e.g. inside .git: "must be run in a work tree"
    }
    const QStringList lines = outputLines(result.standardOutput);
    if (!lines.isEmpty() && lines.first() == QLatin1StringView("true"))
        return {Kind::Unsupported, folder, {}};
    if (lines.size() < 2)
        return {Kind::Missing, folder, {}}; // signals unexpected output to the caller

    const QString root = QDir::cleanPath(lines.at(1));
    const Kind kind = QFileInfo(root) == QFileInfo(folder) ? Kind::RepositoryRoot : Kind::InsideRepository;
    return {kind, folder, root};
}

/// The new `.gitease/` files that are GitEase's own: recorded with the same content, or, before any
/// record exists, every readable note already waiting (written by an older GitEase).
QHash<QString, QString> ownFilesOnDisk(const std::optional<QHash<QString, QString>> &recorded,
                                       const QHash<QString, QByteArray> &newContents, const QHash<QString, QString> &onDisk)
{
    QHash<QString, QString> own;
    if (recorded) {
        for (auto it = recorded->cbegin(); it != recorded->cend(); ++it) {
            if (onDisk.value(it.key()) == it.value())
                own.insert(it.key(), it.value());
        }
        return own;
    }
    for (auto it = newContents.cbegin(); it != newContents.cend(); ++it) {
        if (isNotePath(it.key()) && parseNoteFile(it.value()))
            own.insert(it.key(), onDisk.value(it.key()));
    }
    return own;
}

bool isUntracked(const FileChange &file)
{
    return file.indexCode == '?';
}

// Removes a new file the user wants to throw away. Its content is already in the safety backup.
bool removeNewFile(const QString &root, const QString &path)
{
    const QString absolute = PathUtils::absolutePath(root, path);
    if (!QFileInfo::exists(absolute))
        return true;
    if (!QFile::remove(absolute))
        return false;

    // Tidy up folders that only existed for this file.
    QDir parent = QFileInfo(absolute).absoluteDir();
    const QFileInfo rootInfo(root);
    while (QFileInfo(parent.absolutePath()) != rootInfo && parent.isEmpty()) {
        const QString name = parent.dirName();
        if (!parent.cdUp() || !parent.rmdir(name))
            break;
    }
    return true;
}

} // namespace

GitService::GitService(GitExecutable executable, QObject *parent)
    : IGitBackend(parent)
    , m_executable(std::move(executable))
    , m_state(new RepositoryState(this))
    , m_queue(new OperationQueue(this))
    , m_aheadQueue(new OperationQueue(this))
{
    // Downloading ahead gives way to anything that changes the project: a Sync, a save, a switch.
    connect(m_queue, &OperationQueue::operationChanging, this, [this](GitOperation *operation) {
        if (m_ahead && !operation->isBackground())
            m_ahead->cancel();
    });
}

ScriptedGitOperation *GitService::newOperation(const QString &description)
{
    return new ScriptedGitOperation(description, m_executable);
}

ScriptedGitOperation *GitService::blockedOperation(const QString &description, UserFacingError reason)
{
    auto *operation = newOperation(description);
    operation->addAction([reason](ScriptedGitOperation &self) { self.failWith(reason); });
    return operation;
}

GitOperation *GitService::enqueue(ScriptedGitOperation *operation)
{
    recordInActionLog(operation);
    connect(operation, &GitOperation::commandStarted, this, [this, operation](const GitCommand &command) {
        if (!command.readOnly && !operation->isBackground())
            emit commandRunning(operation->description(), command);
    });
    m_queue->enqueue(operation);
    return operation;
}

void GitService::recordInActionLog(GitOperation *operation)
{
    struct Watch {
        bool changed = false;
        QString localFolder;
        ActionRecord record;
        QSet<QString> entriesBefore;
    };
    auto watch = std::make_shared<Watch>();
    connect(operation, &GitOperation::started, this, [this, watch] {
        const RepoStatus &status = m_state->status();
        watch->localFolder = m_state->localFolder();
        watch->record.version = status.detached ? QString() : status.versionName;
        watch->record.before = status.headCommit;
        for (const PutAsideEntry &entry : m_state->putAside())
            watch->entriesBefore.insert(entry.ref);
    });
    connect(operation, &GitOperation::changing, this, [watch] { watch->changed = true; });
    connect(operation, &GitOperation::finished, this, [this, operation, watch] {
        if (!watch->changed || watch->localFolder.isEmpty() || operation->isBackground())
            return;
        ActionRecord &record = watch->record;
        record.when = QDateTime::currentDateTime();
        record.what = operation->description();
        record.succeeded = operation->state() == GitOperation::State::Succeeded;
        record.errorCode = operation->error().code;
        if (m_state->localFolder() == watch->localFolder) {
            record.after = m_state->status().headCommit;
            for (const PutAsideEntry &entry : m_state->putAside()) {
                if (!watch->entriesBefore.contains(entry.ref))
                    record.backups.append(entry.ref);
            }
        }
        if (!ActionLog::append(watch->localFolder, record))
            qCWarning(logBackup) << "could not add to the action log in" << watch->localFolder;
    });
}

std::optional<UserFacingError> GitService::blockedWhileDeciding() const
{
    if (!m_state->status().needsDecisions())
        return std::nullopt;
    return blocked(QStringLiteral("guard_decisionsWaiting"));
}

std::optional<UserFacingError> GitService::blockedBeforeFirstSnapshot() const
{
    if (m_state->status().hasFirstSnapshot())
        return std::nullopt;
    return blocked(QStringLiteral("guard_needFirstSnapshot"));
}

QString GitService::currentVersionForKeeping() const
{
    const RepoStatus &status = m_state->status();
    return status.detached ? QString() : status.versionName;
}

// ---- Projects ----

GitOperation *GitService::inspectFolder(const QString &folder,
                                        std::function<void(const FolderInspection &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.checkingFolder")));
    const QString absolute = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());

    if (!QFileInfo(absolute).isDir()) {
        operation->addAction([absolute, onResult](ScriptedGitOperation &) {
            onResult({FolderInspection::Kind::Missing, absolute, {}});
        });
        return enqueue(operation);
    }

    GitCommand command{{QStringLiteral("rev-parse"), QStringLiteral("--is-bare-repository"),
                        QStringLiteral("--show-toplevel")},
                       absolute};
    operation->addCommand(command, [command, absolute, onResult](ScriptedGitOperation &self,
                                                                 const GitResult &result) {
        // Failures that aren't about the folder itself (git missing, untrusted folder) are errors.
        const bool folderAnswer = result.succeeded()
            || result.standardError.contains(QLatin1StringView("not a git repository"), Qt::CaseInsensitive)
            || result.standardError.contains(QLatin1StringView("must be run in a work tree"), Qt::CaseInsensitive);
        if (!folderAnswer) {
            self.failWith(command, result);
            return;
        }
        const FolderInspection inspection = interpretRevParse(absolute, result);
        if (result.succeeded() && inspection.kind == FolderInspection::Kind::Missing) {
            self.failWith(GitErrorTranslator::unexpectedOutput(command, result));
            return;
        }
        onResult(inspection);
    });
    return enqueue(operation);
}

GitOperation *GitService::createRepository(const QString &folder)
{
    auto *operation = newOperation(L(QStringLiteral("operation.startingToTrack")));
    operation->addCommand(writeCommand(folder, {QStringLiteral("init")}));
    return enqueue(operation);
}

GitOperation *GitService::openRepository(const QString &root)
{
    const QString cleanRoot = QDir::cleanPath(root);
    auto *operation = newOperation(L(QStringLiteral("operation.openingProject")));
    const GitCommand gitDir{{QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")}, cleanRoot};
    operation->addCommand(gitDir, [this, cleanRoot](ScriptedGitOperation &, const GitResult &result) {
        const QStringList lines = result.succeeded() ? outputLines(result.standardOutput) : QStringList{};
        const QString localFolder = lines.isEmpty()
            ? QString()
            : QDir(QDir::cleanPath(lines.first())).filePath(QStringLiteral("gitease"));
        m_state->open(cleanRoot, localFolder, FileSystemProbe::isCaseSensitive(cleanRoot));
    });
    addPersonalVersionSteps(*operation, cleanRoot);
    addStatusSteps(*operation);
    addOpenRepairSteps(*operation, cleanRoot);
    return enqueue(operation);
}

void GitService::addOpenRepairSteps(ScriptedGitOperation &operation, const QString &root)
{
    operation.addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            return;
        const OpenRepairs repairs = OpenRepairs::plan(m_state->status(), m_state->putAside());
        if (repairs.isEmpty())
            return;
        for (const QString &setting : repairs.staleSettings)
            addUnsetConfigSteps(self, root, setting);
        if (repairs.bringBackStrandedWork)
            addAutoBringBackSteps(self, root, m_state->status().versionName, repairs.allowMovedBase);
        addStatusSteps(self);
    });
}

void GitService::closeRepository()
{
    m_queue->cancelAll();
    m_aheadQueue->cancelAll();
    m_aheadTip.clear();
    m_autoTried.clear();
    m_locksReadFor.clear();
    m_state->close();
}

GitOperation *GitService::refreshStatus()
{
    if (m_pendingRefresh && m_pendingRefresh->state() == GitOperation::State::Pending)
        return m_pendingRefresh;

    auto *operation = newOperation(L(QStringLiteral("operation.lookingForChanges")));
    addStatusSteps(*operation);
    m_pendingRefresh = operation;
    return enqueue(operation);
}

void GitService::addStatusSteps(ScriptedGitOperation &operation)
{
    // Commands are built when the step runs, so they always target the repository open at that time.
    operation.addAction([this](ScriptedGitOperation &self) {
        if (!m_state->isOpen()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        auto status = std::make_shared<RepoStatus>();
        auto kept = std::make_shared<QList<PutAsideEntry>>();

        const GitCommand command{{QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("-z"),
                                  QStringLiteral("--branch"), QStringLiteral("--untracked-files=all")},
                                 root};
        self.addCommand(command, [command, status](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded()) {
                step.failWith(command, result);
                return;
            }
            std::optional<RepoStatus> parsed = parseStatus(result.standardOutput);
            if (!parsed)
                step.failWith(GitErrorTranslator::unexpectedOutput(command, result));
            else
                *status = std::move(*parsed);
        });

        // GitEase's own new files, even when the project's ignore list covers `.gitease/` (waiting notes
        // must still be found, and committed with `add --force`).
        const GitCommand ownIgnored{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--others"), QStringLiteral("--ignored"),
                                     QStringLiteral("--exclude-standard"), QStringLiteral("--"), QString(kGiteaseFolder)},
                                    root};
        self.addCommand(ownIgnored, [status](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            for (const QByteArray &raw : result.standardOutput.split('\0')) {
                const QString path = QString::fromUtf8(raw);
                if (path.isEmpty())
                    continue;
                const bool listed = std::any_of(status->files.cbegin(), status->files.cend(),
                                                [&path](const FileChange &file) { return file.path == path; });
                if (!listed)
                    status->files.append({path, {}, ChangeKind::New, '?', '?'});
            }
        });

        // Where the shared history of notes, tags and settings is (docs/06): screens reload when it moves.
        const GitCommand shared{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                 QString(SharedRecords::kRef) + QStringLiteral("^{commit}")},
                                root};
        self.addCommand(shared, [status](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                status->sharedCommit = firstLine(result.standardOutput);
        });

        // Where every version is: lining up, deleting or a check online move versions other than the current one.
        const GitCommand tips{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname) %(refname)"),
                               QStringLiteral("refs/heads"), QStringLiteral("refs/remotes")},
                              root};
        self.addCommand(tips, [status](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                status->versionTips = QString::fromLatin1(QCryptographicHash::hash(result.standardOutput, QCryptographicHash::Sha1).toHex());
        });

        // Bringing another version in and waiting for decisions?
        const GitCommand mergeHead{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                    QStringLiteral("MERGE_HEAD")},
                                   root};
        self.addCommand(mergeHead, [status](ScriptedGitOperation &, const GitResult &result) {
            status->merging = result.succeeded();
        });

        // What GitEase itself is in the middle of.
        const GitCommand settings{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-regexp"),
                                   QStringLiteral("^gitease\\.")},
                                  root};
        self.addCommand(settings, [status](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return; // exit code 1: nothing set
            for (const QString &line : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QString key = line.section(QLatin1Char(' '), 0, 0);
                const QString value = line.section(QLatin1Char(' '), 1);
                if (key == QLatin1StringView("gitease.visitreturn"))
                    status->visitReturnVersion = value;
                else if (key == QLatin1StringView("gitease.bringinversion"))
                    status->bringInVersion = value;
                else if (key == QLatin1StringView("gitease.bringbackpending"))
                    status->pendingBringBack = value;
                else if (key == QLatin1StringView("gitease.syncpending"))
                    status->syncVersion = value;
                else if (key == QLatin1StringView("gitease.lineuppending"))
                    status->lineUpPending = value;
            }
        });

        const GitCommand remote{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("remote.%1.url").arg(server())}, root};
        self.addCommand(remote, [status](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                status->remoteUrl = firstLine(result.standardOutput);
        });

        // Syncing and waiting for decisions while replaying snapshots? Git keeps its state in a folder.
        const GitCommand replayFolder{{QStringLiteral("rev-parse"), QStringLiteral("--git-path"), QStringLiteral("rebase-merge")}, root};
        self.addCommand(replayFolder, [root, status](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            const QString folder = PathUtils::absolutePath(root, firstLine(result.standardOutput));
            QFile headName(QDir(folder).filePath(QStringLiteral("head-name")));
            if (!QFileInfo(folder).isDir() || !headName.open(QIODevice::ReadOnly))
                return;
            status->replaying = true;
            status->detached = false;
            status->versionName = QString::fromUtf8(headName.readAll()).trimmed().remove(QRegularExpression(QStringLiteral("^refs/heads/")));
        });

        const GitCommand keptWork{SafetyPoints::listArguments(), root};
        self.addCommand(keptWork, [kept](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                *kept = SafetyPoints::parseEntries(result.standardOutput);
        });

        self.addAction([this, root, status, kept](ScriptedGitOperation &step) {
            if (m_state->root() != root)
                return; // a different project was opened meanwhile
            if (!status->detached)
                status->visitReturnVersion.clear(); // left over from a visit ended by another tool
            status->branch = status->versionName;
            status->versionName = versionOfBranch(status->branch);
            const bool hasSnapshot = status->hasFirstSnapshot();
            QHash<QString, QByteArray> newContents;
            QHash<QString, QString> onDisk;
            for (const FileChange &file : std::as_const(status->files)) {
                if (!isGiteasePath(file.path) || file.kind != ChangeKind::New)
                    continue;
                QFile in(PathUtils::absolutePath(root, file.path));
                if (!in.open(QIODevice::ReadOnly))
                    continue;
                const QByteArray content = in.readAll();
                onDisk.insert(file.path, OwnFiles::hashOf(content));
                newContents.insert(file.path, content);
            }

            const QString localFolder = m_state->localFolder();
            const std::optional<QHash<QString, QString>> recorded = OwnFiles::read(localFolder);
            const QHash<QString, QString> own = ownFilesOnDisk(recorded, newContents, onDisk);
            if (!localFolder.isEmpty() && (!recorded || own != *recorded))
                OwnFiles::write(localFolder, own);

            const GiteaseRepair repair = planGiteaseRepair(status->files, own, onDisk);
            QList<std::pair<QString, NoteFile>> waiting;
            for (auto it = newContents.cbegin(); it != newContents.cend(); ++it) {
                if (!isNotePath(it.key()) || !own.contains(it.key()))
                    continue;
                if (std::optional<NoteFile> parsed = parseNoteFile(it.value()))
                    waiting.append({it.key(), std::move(*parsed)});
            }
            // File notes waiting in the local folder for the next save of their file.
            const QString held = SharedRecords::heldFolder(localFolder);
            QDirIterator heldFiles(held, {QStringLiteral("*.json")}, QDir::Files, QDirIterator::Subdirectories);
            while (!held.isEmpty() && heldFiles.hasNext()) {
                const QString path = heldFiles.next();
                QFile in(path);
                std::optional<NoteFile> parsed = in.open(QIODevice::ReadOnly) ? parseNoteFile(in.readAll()) : std::nullopt;
                if (parsed)
                    waiting.append({SharedRecords::projectPathOf(QDir(held).relativeFilePath(path)), std::move(*parsed)});
            }
            status->files.removeIf([](const FileChange &file) {
                return isNotePath(file.path) || (isGiteasePath(file.path) && file.kind != ChangeKind::Conflicted);
            });
            const bool deciding = status->needsDecisions();
            m_state->setPutAside(std::move(*kept));
            m_state->setPendingNotes(pendingNotes(waiting));
            m_state->setStatus(std::move(*status));
            // A checkout writes files anew, without the read-only mark of a file someone else holds.
            if (m_locksReadFor == root)
                ReadOnlyGuard::apply(root, localFolder, m_state->locks(), true);
            if (hasSnapshot && m_state->caseSensitive() == false)
                addCaseMismatchSteps(step, root);
            if (repair.isEmpty())
                m_lastRepair.clear();
            else if (!deciding)
                repairGiteaseFolder(repair);
        });
    });
}

void GitService::repairGiteaseFolder(const GiteaseRepair &repair)
{
    const QStringList paths = repair.restore + repair.remove;
    if (m_pendingRepair || paths == m_lastRepair)
        return;
    m_lastRepair = paths;
    qCInfo(logBackup).noquote() << "putting .gitease back to the last snapshot:" << paths.join(QStringLiteral(", "));

    auto *operation = newOperation(L(QStringLiteral("operation.repairingGiteaseFolder")));
    const QString root = m_state->root();
    addCreateBackupSteps(*operation, root, QStringLiteral("repair"), currentVersionForKeeping());
    QStringList remove = repair.remove;
    if (!repair.restore.isEmpty()) {
        if (m_state->status().hasFirstSnapshot()) {
            operation->addCommand(pathspecCommand(root, {QStringLiteral("restore"), QStringLiteral("--source=HEAD"),
                                                         QStringLiteral("--staged"), QStringLiteral("--worktree")},
                                                  repair.restore));
        } else {
            operation->addCommand(pathspecCommand(root, {QStringLiteral("rm"), QStringLiteral("--cached"),
                                                         QStringLiteral("--quiet"), QStringLiteral("--ignore-unmatch")},
                                                  repair.restore));
            remove += repair.restore;
        }
    }
    if (!remove.isEmpty()) {
        operation->addAction([root, remove](ScriptedGitOperation &self) {
            for (const QString &path : remove) {
                if (!removeNewFile(root, path)) {
                    self.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_fileNotRemoved"),
                                          {{QStringLiteral("file"), PathUtils::displayPath(path)}}));
                    return;
                }
            }
        });
    }
    addStatusSteps(*operation);
    m_pendingRepair = enqueue(operation);
}

void GitService::addCaseMismatchSteps(ScriptedGitOperation &operation, const QString &root)
{
    // One check at a time. A refresh while one runs asks for another afterwards: the running one
    // may have read the folder before the change this refresh is about.
    if (m_caseScanRunning) {
        m_caseScanAgain = true;
        return;
    }
    GitCommand listFiles{{QStringLiteral("ls-files"), QStringLiteral("-z")}, root};
    operation.addCommand(listFiles, [this, root](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded() || m_state->root() != root)
            return; // this check is a nice-to-have; never fail a refresh because of it
        // Reading every folder of a big project takes seconds, so it happens off the interface thread:
        // it only feeds a warning, which can come a moment later.
        m_caseScanRunning = true;
        const QByteArray output = result.standardOutput;
        auto *watcher = new QFutureWatcher<QList<CaseMismatch>>(this);
        connect(watcher, &QFutureWatcher<QList<CaseMismatch>>::finished, this, [this, watcher, root] {
            m_caseScanRunning = false;
            watcher->deleteLater();
            if (m_state->root() != root)
                return;
            if (std::exchange(m_caseScanAgain, false)) {
                // Possibly out of date: look again rather than show it.
                auto *again = newOperation(L(QStringLiteral("operation.checkingCaseRenames")));
                addCaseMismatchSteps(*again, root);
                enqueue(again);
                return;
            }
            m_state->setCaseMismatches(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run([root, output] {
            QStringList tracked;
            for (const QByteArray &path : output.split('\0')) {
                if (!path.isEmpty())
                    tracked.append(QString::fromUtf8(path));
            }
            return tracked.size() > kMaxCaseScanFiles ? QList<CaseMismatch>() : findCaseMismatches(root, tracked);
        }));
    });
}

// ---- Changed files ----

void GitService::replacePendingDiff(const QObject *requester, GitOperation *operation)
{
    const QPointer<GitOperation> waiting = m_pendingDiffs.value(requester);
    if (waiting && waiting->state() == GitOperation::State::Pending)
        m_queue->removePending(waiting); // the user moved on to another file on the same screen
    if (operation)
        m_pendingDiffs.insert(requester, operation);
    else
        m_pendingDiffs.remove(requester);
}

GitOperation *GitService::loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult,
                                  const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString root = m_state->root();
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();
    operation->addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            self.finishEarly();
    });
    DiffLoader::addSteps(*operation, root, file, {hasSnapshot ? QStringLiteral("HEAD") : QString(), QString(), m_state->status().replaying},
                         std::move(onResult));
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::saveSnapshot(const QString &message, const QList<FileChange> &files, const QString &note,
                                       const QStringList &noteMentions, const QStringList &tags)
{
    const QString description = L(QStringLiteral("operation.savingSnapshot"));
    const RepoStatus &status = m_state->status();
    if (status.isVisiting()) {
        return enqueue(blockedOperation(description, problem(UserFacingError::Kind::NeedsNewVersion, QStringLiteral("guard_newVersionToSaveHere"), {})));
    }
    if (files.isEmpty()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noFilesTicked"))));
    }
    if (message.trimmed().isEmpty()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_describeSnapshot"))));
    }
    if (anyConflicted(files) || status.needsDecisions()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));
    }
    // Somebody reserved one of these files, so a snapshot with it could never be uploaded.
    const QStringList reserved = lockedByOthers(files, m_state->locks());
    if (!reserved.isEmpty()) {
        const FileLock *lock = lockFor(m_state->locks(), reserved.constFirst());
        const QString owner = lock ? lock->owner : L(QStringLiteral("common.someoneElse"));
        // One reserved file can name the person and the file; several can only be counted.
        const UserFacingError stopped =
            reserved.size() == 1
                ? blocked(QStringLiteral("guard_oneFileReserved"),
                          {{QStringLiteral("person"), owner},
                           {QStringLiteral("file"), reserved.constFirst()}})
                : blocked(QStringLiteral("guard_manyFilesReserved"),
                          {{QStringLiteral("count"), reserved.size()},
                           {QStringLiteral("files"), reserved.join(QStringLiteral(", "))}});
        return enqueue(blockedOperation(description, stopped));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    // 1. Who is saving? Checked up front so nothing gets half-done without a name.
    addIdentityCheckSteps(*operation, root);

    // 2. Stage exactly the chosen files. Only files whose working copy differs need `add`;
    //    already-staged changes (e.g. a rename) are picked up by the commit's pathspec.
    QStringList toAdd;
    QStringList toCommit;
    for (const FileChange &file : files) {
        if (file.worktreeCode != '.')
            toAdd.append(file.path);
        toCommit.append(file.path);
        if (!file.originalPath.isEmpty())
            toCommit.append(file.originalPath);
    }
    // File notes left from Changed files belong to the snapshot that saves their file (docs/06).
    QStringList waitingNotes;
    for (const Note &waiting : m_state->pendingNotes()) {
        if (toCommit.contains(waiting.file) && !waitingNotes.contains(waiting.notePath))
            waitingNotes.append(waiting.notePath);
    }
    if (!toAdd.isEmpty())
        operation->addCommand(pathspecCommand(root, {QStringLiteral("add"), QStringLiteral("--all")}, toAdd));

    // 3. Commit only those paths; anything else stays as it is.
    addCommitSteps(*operation, root, message, toCommit);

    // 4. The note and the tags written with the save, and the waiting file notes, go to the shared
    //    history about the new snapshot: none of them is part of it, so none makes a snapshot of its own.
    if (note.trimmed().isEmpty() && tags.isEmpty() && waitingNotes.isEmpty()) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }
    auto saved = std::make_shared<Snapshot>();
    operation->addCommand(GitCommand{QStringList{QStringLiteral("log"), QStringLiteral("-1")} + logFormatArguments()
                                         + QStringList{QStringLiteral("HEAD")},
                                     root},
                          [saved](ScriptedGitOperation &self, const GitResult &result) {
                              const std::optional<QList<Snapshot>> read = result.succeeded() ? parseLog(result.standardOutput) : std::nullopt;
                              if (!read || read->isEmpty())
                                  self.failWith(blocked(QStringLiteral("guard_noteNotWritten")));
                              else
                                  *saved = read->first();
                          });
    const QString localFolder = m_state->localFolder();
    auto shared = std::make_shared<SharedFiles>();
    operation->addAction([this, root, localFolder, saved, shared, waitingNotes, note, noteMentions, tags](ScriptedGitOperation &self) {
        const auto keep = [shared](ScriptedGitOperation &, const QString &path, const QByteArray &json) {
            shared->append({SharedRecords::sharedPathOf(path), json});
        };
        for (const QString &path : waitingNotes) {
            QFile in(SharedRecords::heldLocation(root, localFolder, path));
            std::optional<NoteFile> file = in.open(QIODevice::ReadOnly) ? parseNoteFile(in.readAll()) : std::nullopt;
            if (!file)
                continue;
            file->targetCommit = saved->id;
            file->targetSubject = saved->subject;
            file->targetTime = saved->when;
            shared->append({SharedRecords::sharedPathOf(path), serializeNoteFile(*file)});
        }
        if (!note.trimmed().isEmpty())
            addWriteNoteSteps(self, root, *saved, QString(), note, noteMentions, keep);
        if (!tags.isEmpty())
            addWriteNoteSteps(self, root, *saved, QString(), tagsNoteText(tags), {}, keep, QString(kTagsKind));
        self.addAction([this, root, localFolder, saved, shared, waitingNotes](ScriptedGitOperation &write) {
            addWriteSharedSteps(write, root, shared, L(QStringLiteral("notes.snapshotTitle"), {{QStringLiteral("title"), saved->subject}}));
            write.addAction([root, localFolder, waitingNotes](ScriptedGitOperation &) {
                for (const QString &path : waitingNotes)
                    QFile::remove(SharedRecords::heldLocation(root, localFolder, path));
            });
        });
    });

    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::discardChanges(const QList<FileChange> &files,
                                         std::function<void(const QString &backupRef)> onBackup)
{
    const QString description = L(QStringLiteral("operation.discardingChanges"));
    if (files.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noFilesToDiscard"))));
    if (anyConflicted(files) || m_state->status().needsDecisions()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeDiscarding"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();

    // 1. Programs like Photoshop lock open files; stop before anything happens.
    operation->addAction([this, root, files](ScriptedGitOperation &self) {
        if (!m_executable.platform)
            return;
        for (const FileChange &file : files) {
            const QString absolute = PathUtils::absolutePath(root, file.path);
            if (QFileInfo::exists(absolute) && m_executable.platform->isFileInUse(absolute)) {
                self.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_fileOpenElsewhere"), {{QStringLiteral("file"), PathUtils::displayPath(file.path)}}));
                return;
            }
        }
    });

    // 2. Safety backup of everything, so this can be undone.
    auto backupRef = std::make_shared<QString>();
    const QString reason = QStringLiteral("discard");
    const QString version = currentVersionForKeeping();
    if (const std::optional<PutAsideEntry> previous
        = SafetyPoints::foldTarget(m_state->putAside(), reason, version, QDateTime::currentDateTime())) {
        SafetyPoints::addCreateFoldingSteps(*operation, root, reason, version, *previous, backupRef);
        operation->addAction([this](ScriptedGitOperation &) { tidyBackups(); });
    } else {
        addCreateBackupSteps(*operation, root, reason, version, backupRef);
    }
    if (onBackup)
        operation->addAction([backupRef, onBackup](ScriptedGitOperation &) { onBackup(*backupRef); });

    // 3. Put tracked files back; remove new ones.
    QStringList trackedPaths;
    QStringList newPaths;
    for (const FileChange &file : files) {
        if (isUntracked(file) || !hasSnapshot) {
            newPaths.append(file.path);
            if (!isUntracked(file))
                trackedPaths.append(file.path); // staged in a project without snapshots
            continue;
        }
        trackedPaths.append(file.path);
        if (!file.originalPath.isEmpty())
            trackedPaths.append(file.originalPath);
    }

    if (!trackedPaths.isEmpty()) {
        if (hasSnapshot) {
            // Restores content and staging from the last snapshot; files not in it are removed.
            operation->addCommand(pathspecCommand(root, {QStringLiteral("restore"), QStringLiteral("--source=HEAD"),
                                                         QStringLiteral("--staged"), QStringLiteral("--worktree")},
                                                  trackedPaths));
        } else {
            operation->addCommand(pathspecCommand(root, {QStringLiteral("rm"), QStringLiteral("--cached"),
                                                         QStringLiteral("--quiet")},
                                                  trackedPaths));
        }
    }
    if (!newPaths.isEmpty()) {
        operation->addAction([root, newPaths](ScriptedGitOperation &self) {
            for (const QString &path : newPaths) {
                if (!removeNewFile(root, path)) {
                    self.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_fileNotRemoved"), {{QStringLiteral("file"), PathUtils::displayPath(path)}}));
                    return;
                }
            }
        });
    }

    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::includeCaseRenames(const QList<CaseMismatch> &renames)
{
    auto *operation = newOperation(L(QStringLiteral("operation.recordingRenames")));
    const QString root = m_state->root();
    QStringList oldPaths;
    QStringList newPaths;
    for (const CaseMismatch &rename : renames) {
        oldPaths.append(rename.trackedPath);
        newPaths.append(rename.diskPath);
    }
    if (!renames.isEmpty()) {
        operation->addCommand(pathspecCommand(root, {QStringLiteral("rm"), QStringLiteral("--cached"),
                                                     QStringLiteral("--quiet")},
                                              oldPaths));
        operation->addCommand(pathspecCommand(root, {QStringLiteral("add")}, newPaths));
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Timeline ----

GitOperation *GitService::loadActivity(std::function<void(const QList<Snapshot> &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingActivity")));
    if (!m_state->status().hasFirstSnapshot()) {
        operation->addAction([onResult](ScriptedGitOperation &) { onResult({}); });
        return enqueue(operation);
    }
    // Versions only, here and online: kept work, backups and the shared history are nobody's snapshots.
    QStringList arguments{QStringLiteral("log"), QStringLiteral("--no-merges"),
                          QStringLiteral("--max-count=%1").arg(kMaxActivitySnapshots)};
    arguments += logFormatArguments();
    arguments << QStringLiteral("--branches") << QStringLiteral("HEAD") << QStringLiteral("--remotes=") + server();
    const GitCommand log{arguments, m_state->root()};
    operation->addCommand(log, [log, onResult](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(log, result);
            return;
        }
        std::optional<QList<Snapshot>> snapshots = parseLog(result.standardOutput);
        if (!snapshots) {
            self.failWith(GitErrorTranslator::unexpectedOutput(log, result));
            return;
        }
        snapshots->removeIf([](const Snapshot &snapshot) { return isNoteSnapshot(snapshot); });
        onResult(*snapshots);
    });
    return enqueue(operation);
}

GitOperation *GitService::loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingTimeline")));
    const QString root = m_state->root();
    if (!m_state->status().hasFirstSnapshot()) {
        operation->addAction([onResult](ScriptedGitOperation &) { onResult({}); });
        return enqueue(operation);
    }

    struct Collected {
        QList<VersionTip> versions;
        QString currentVersion;
        QString head;
        bool hasRemote = false;
        QList<Snapshot> snapshots;
        QSet<QString> notUploaded;
        QList<PutAsideEntry> kept;
        QSet<QString> inHistory; // only for the current version's history
        QList<Snapshot> incoming;
        QList<VersionTip> onlineTips; // All versions only: origin's versions
        QSet<QString> notGotYet;      // All versions only: snapshots only online
    };
    auto collected = std::make_shared<Collected>();

    const GitCommand listVersions{versionTipArguments(), root};
    operation->addCommand(listVersions, [this, collected, listVersions](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(listVersions, result);
            return;
        }
        for (VersionTip tip : parseVersionTips(result.standardOutput)) {
            tip.name = versionOfBranch(tip.name);
            if (!tip.name.isEmpty())
                collected->versions.append(tip);
        }
    });

    GitCommand current{{QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("--short"), QStringLiteral("HEAD")}, root};
    operation->addCommand(current, [this, collected](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded()) // fails while visiting an old snapshot; that's fine
            collected->currentVersion = versionOfBranch(QString::fromUtf8(result.standardOutput).trimmed());
    });

    GitCommand head{{QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, root};
    operation->addCommand(head, [collected](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded())
            collected->head = firstLine(result.standardOutput);
    });

    const QString remote = server();
    GitCommand remotes{{QStringLiteral("remote")}, root};
    operation->addCommand(remotes, [collected, remote](ScriptedGitOperation &, const GitResult &result) {
        collected->hasRemote = result.succeeded()
                               && QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts).contains(remote);
    });

    const GitCommand keptWork{SafetyPoints::listArguments(), root};
    operation->addCommand(keptWork, [collected](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded())
            collected->kept = SafetyPoints::parseEntries(result.standardOutput);
    });

    // Both views read every version, so each snapshot is named after the version it was made in.
    // All versions also reads the online copy's, to show what Sync would bring in.
    const QStringList revisions{QStringLiteral("--branches"), QStringLiteral("HEAD")};
    QStringList logRevisions = revisions;
    if (allVersions) {
        logRevisions << QStringLiteral("--remotes=") + remote;
        const GitCommand listOnline{onlineTipArguments(remote), root};
        operation->addCommand(listOnline, [collected](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            collected->onlineTips = parseVersionTips(result.standardOutput);
            collected->onlineTips.removeIf([](const VersionTip &tip) { return tip.name == QLatin1String("HEAD"); });
        });
    }
    if (!allVersions) {
        GitCommand history{{QStringLiteral("rev-list"), QStringLiteral("--max-count=%1").arg(kMaxTimelineSnapshots),
                            QStringLiteral("HEAD")}, root};
        operation->addCommand(history, [collected, history](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded()) {
                self.failWith(history, result);
                return;
            }
            for (const QByteArray &line : result.standardOutput.split('\n')) {
                if (!line.trimmed().isEmpty())
                    collected->inHistory.insert(QString::fromLatin1(line.trimmed()));
            }
        });
    }
    QStringList logArguments{QStringLiteral("log"), QStringLiteral("--date-order"),
                             QStringLiteral("--max-count=%1").arg(kMaxTimelineSnapshots)};
    logArguments += logFormatArguments();
    logArguments += logRevisions;
    const GitCommand log{logArguments, root};
    operation->addCommand(log, [collected, log](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(log, result);
            return;
        }
        std::optional<QList<Snapshot>> snapshots = parseLog(result.standardOutput);
        if (!snapshots)
            self.failWith(GitErrorTranslator::unexpectedOutput(log, result));
        else
            collected->snapshots = std::move(*snapshots);
    });

    // Settings snapshots made before settings moved to the shared history (docs/06) are hidden like
    // note snapshots, but only when they changed nothing outside `.gitease/`: a title alone could be anyone's.
    operation->addAction([collected, root](ScriptedGitOperation &self) {
        for (qsizetype i = 0; i < collected->snapshots.size(); ++i) {
            const Snapshot &snapshot = collected->snapshots.at(i);
            if (snapshot.isMerge() || isNoteSnapshot(snapshot) || !isOldSettingsTitle(snapshot.subject))
                continue;
            const GitCommand changed{{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("--no-commit-id"), QStringLiteral("--name-only"),
                                      QStringLiteral("-z"), QStringLiteral("--root"), snapshot.id},
                                     root};
            self.addCommand(changed, [collected, i](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                QStringList paths;
                for (const QByteArray &path : result.standardOutput.split('\0')) {
                    if (!path.isEmpty())
                        paths.append(QString::fromUtf8(path));
                }
                if (!paths.isEmpty() && std::all_of(paths.cbegin(), paths.cend(), [](const QString &path) { return isGiteasePath(path); }))
                    markAsNoteSnapshot(collected->snapshots[i]);
            });
        }
    });

    // Snapshots not on any online copy yet ("not uploaded"). Only meaningful with a remote.
    operation->addAction([collected, root, revisions](ScriptedGitOperation &self) {
        if (!collected->hasRemote)
            return;
        QStringList args{QStringLiteral("log"), QStringLiteral("--format=%H")};
        args += revisions;
        args << QStringLiteral("--not") << QStringLiteral("--remotes");
        self.addCommand(GitCommand{args, root}, [collected](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            for (const QByteArray &line : result.standardOutput.split('\n')) {
                if (!line.trimmed().isEmpty())
                    collected->notUploaded.insert(QString::fromLatin1(line.trimmed()));
            }
        });
    });

    if (allVersions) {
        operation->addAction([collected, root, remote, revisions](ScriptedGitOperation &self) {
            if (!collected->hasRemote)
                return;
            QStringList args{QStringLiteral("log"), QStringLiteral("--format=%H"), QStringLiteral("--remotes=") + remote,
                             QStringLiteral("--not")};
            args += revisions;
            self.addCommand(GitCommand{args, root}, [collected](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                for (const QByteArray &line : result.standardOutput.split('\n')) {
                    if (!line.trimmed().isEmpty())
                        collected->notGotYet.insert(QString::fromLatin1(line.trimmed()));
                }
            });
        });
    }

    if (!allVersions) {
        operation->addAction([collected, root, remote](ScriptedGitOperation &self) {
            if (!collected->hasRemote || collected->currentVersion.isEmpty())
                return;
            QStringList args{QStringLiteral("log"), QStringLiteral("--no-merges"),
                             QStringLiteral("--max-count=%1").arg(kMaxIncomingSnapshots)};
            args += logFormatArguments();
            args << QStringLiteral("HEAD..refs/remotes/%1/").arg(remote) + collected->currentVersion << QStringLiteral("--");
            self.addCommand(GitCommand{args, root}, [collected](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                if (std::optional<QList<Snapshot>> snapshots = parseLog(result.standardOutput))
                    collected->incoming = std::move(*snapshots);
            });
        });
    }

    operation->addAction([collected, allVersions, onResult](ScriptedGitOperation &) {
        if (allVersions)
            collected->kept.removeIf([](const PutAsideEntry &entry) { return entry.kind == PutAsideEntry::Kind::Backup; });
        collected->kept = SafetyPoints::foldForTimeline(collected->kept);
        if (allVersions) {
            hideNoteSnapshots(collected->snapshots, collected->versions, collected->onlineTips, collected->head);
            onResult(buildTimeline(collected->snapshots, collected->versions, collected->currentVersion,
                                   collected->notUploaded, collected->kept, collected->head, collected->onlineTips,
                                   collected->notGotYet));
        } else {
            Timeline history = buildVersionHistory(collected->snapshots, collected->versions, collected->currentVersion,
                                                   collected->notUploaded, collected->kept, collected->head,
                                                   collected->inHistory);
            history.incoming = std::move(collected->incoming);
            onResult(history);
        }
    });
    return enqueue(operation);
}

GitOperation *GitService::loadSnapshotFiles(const Snapshot &snapshot,
                                            std::function<void(const QList<FileChange> &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingSnapshot")));
    QStringList args{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("-M"),
                     QStringLiteral("--name-status"), QStringLiteral("--no-commit-id")};
    if (snapshot.parents.isEmpty())
        args << QStringLiteral("--root") << snapshot.id;
    else
        args << snapshot.parents.first() << snapshot.id; // merges: what came in compared with the version it continued
    const GitCommand command{args, m_state->root()};
    operation->addCommand(command, [command, onResult](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(command, result);
            return;
        }
        std::optional<QList<FileChange>> files = parseNameStatus(result.standardOutput);
        if (!files) {
            self.failWith(GitErrorTranslator::unexpectedOutput(command, result));
            return;
        }
        files->removeIf([](const FileChange &file) { return isNotePath(file.path); });
        onResult(*files);
    });
    return enqueue(operation);
}

GitOperation *GitService::loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult,
                                           const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const DiffLoader::Revisions revisions{snapshot.parents.isEmpty() ? QString() : snapshot.parents.first(), snapshot.id};
    DiffLoader::addSteps(*operation, m_state->root(), file, revisions, std::move(onResult));
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path,
                                                const QString &pathInSnapshot)
{
    if (pathInSnapshot.isEmpty() || pathInSnapshot == path)
        return restoreFilesFromSnapshot(snapshot, {path});
    const QString description = L(QStringLiteral("operation.restoringFile"));
    if (path.isEmpty() || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noFileToRestore"))));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeRestoring"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    addIdentityCheckSteps(*operation, root);
    addCreateBackupSteps(*operation, root, QStringLiteral("restore"), currentVersionForKeeping());
    const GitCommand show{{QStringLiteral("cat-file"), QStringLiteral("--filters"), snapshot.id + QLatin1Char(':') + pathInSnapshot}, root};
    operation->addCommand(show, [root, path, show](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(show, result);
            return;
        }
        const QString absolute = PathUtils::absolutePath(root, path);
        QDir().mkpath(QFileInfo(absolute).path());
        QFile out(absolute);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(result.standardOutput) != result.standardOutput.size())
            self.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
    });
    operation->addCommand(pathspecCommand(root, {QStringLiteral("add")}, {path}));
    addCommitSteps(*operation, root,
                   L(QStringLiteral("snapshotMessage.restoredFile"), {{QStringLiteral("file"), path}, {QStringLiteral("snapshot"), snapshot.subject}}), {path});
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::restoreFilesFromSnapshot(const Snapshot &snapshot, const QStringList &paths)
{
    const QString description = L(QStringLiteral("operation.restoringFile"));
    if (paths.isEmpty() || paths.contains(QString()) || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noFileToRestore"))));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeRestoring"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    addIdentityCheckSteps(*operation, root);
    addCreateBackupSteps(*operation, root, QStringLiteral("restore"), currentVersionForKeeping());
    operation->addCommand(pathspecCommand(root, {QStringLiteral("restore"), QStringLiteral("--source=") + snapshot.id,
                                                 QStringLiteral("--staged"), QStringLiteral("--worktree")},
                                          paths));
    const QString message = paths.size() == 1
        ? L(QStringLiteral("snapshotMessage.restoredFile"), {{QStringLiteral("file"), paths.first()}, {QStringLiteral("snapshot"), snapshot.subject}})
        : Ln(QStringLiteral("snapshotMessage.restoredFiles"), paths.size(), {{QStringLiteral("snapshot"), snapshot.subject}});
    addCommitSteps(*operation, root, message, paths);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Identity ----

GitOperation *GitService::readIdentity(std::function<void(const Identity &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.readingIdentity")));
    const QString folder = m_state->isOpen() ? m_state->root() : QDir::homePath();
    auto identity = std::make_shared<Identity>();
    for (const char *key : {"user.name", "user.email"}) {
        const bool isName = qstrcmp(key, "user.name") == 0;
        GitCommand readKey{{QStringLiteral("config"), QStringLiteral("--get"), QString::fromLatin1(key)}, folder};
        operation->addCommand(readKey, [identity, isName](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                (isName ? identity->name : identity->email) = QString::fromUtf8(result.standardOutput).trimmed();
        });
    }
    operation->addAction([identity, onResult](ScriptedGitOperation &) { onResult(*identity); });
    return enqueue(operation);
}

GitOperation *GitService::saveIdentity(const Identity &identity, bool forAllProjects)
{
    if (!identity.isComplete()) {
        return enqueue(blockedOperation(L(QStringLiteral("operation.savingIdentity")), blocked(QStringLiteral("guard_nameAndEmailNeeded"))));
    }
    auto *operation = newOperation(L(QStringLiteral("operation.savingIdentity")));
    const bool global = forAllProjects || !m_state->isOpen();
    const QString folder = m_state->isOpen() ? m_state->root() : QDir::homePath();
    const QList<std::pair<QString, QString>> values{{QStringLiteral("user.name"), identity.name.trimmed()},
                                                    {QStringLiteral("user.email"), identity.email.trimmed()}};
    for (const auto &[key, value] : values) {
        operation->addCommand(writeCommand(folder, {QStringLiteral("config"),
                                                    global ? QStringLiteral("--global") : QStringLiteral("--local"),
                                                    key, value}));
        if (!global || !m_state->isOpen())
            continue;
        const GitCommand ownValue{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"), key}, folder};
        operation->addCommand(ownValue, [folder, key, value](ScriptedGitOperation &self, const GitResult &result) {
            if (result.succeeded())
                self.addCommand(writeCommand(folder, {QStringLiteral("config"), QStringLiteral("--local"), key, value}));
        });
    }
    return enqueue(operation);
}

} // namespace gitease::core
