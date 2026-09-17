#include "core/service/GitService.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/FileSystemProbe.h"
#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/parsing/LogParser.h"
#include "core/parsing/StatusParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace gitease::core {
namespace {

// Beyond this many tracked files, the capital-letter rename check is skipped to stay fast.
constexpr qsizetype kMaxCaseScanFiles = 50000;

// The timeline shows at most this many of the newest snapshots.
constexpr int kMaxTimelineSnapshots = 2000;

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

// Paths passed on stdin, NUL-separated, taken literally (no wildcards) — safe for any name and count.
GitCommand pathspecCommand(const QString &root, QStringList arguments, const QStringList &paths)
{
    arguments << QStringLiteral("--pathspec-from-file=-") << QStringLiteral("--pathspec-file-nul");
    GitCommand command{std::move(arguments), root};
    command.readOnly = false;
    command.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    for (const QString &path : paths) {
        command.standardInput += path.toUtf8();
        command.standardInput += '\0';
    }
    return command;
}

UserFacingError notAllowed(const QString &title, const QString &message, const QString &suggestion)
{
    return {UserFacingError::Kind::NotAllowed, title, message, suggestion, {}};
}

bool hasConflicts(const QList<FileChange> &files)
{
    return std::any_of(files.cbegin(), files.cend(),
                       [](const FileChange &file) { return file.kind == ChangeKind::Conflicted; });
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

QString serviceText(const char *text)
{
    return QCoreApplication::translate("GitService", text);
}

// Fails the operation with IdentityMissing if no name or email is configured.
void addIdentityCheckSteps(ScriptedGitOperation &operation, const QString &root)
{
    auto identity = std::make_shared<Identity>();
    for (const char *key : {"user.name", "user.email"}) {
        const bool isName = qstrcmp(key, "user.name") == 0;
        GitCommand readKey{{QStringLiteral("config"), QStringLiteral("--get"), QString::fromLatin1(key)}, root};
        operation.addCommand(readKey, [identity, isName, readKey](ScriptedGitOperation &self, const GitResult &result) {
            if (result.succeeded())
                (isName ? identity->name : identity->email) = QString::fromUtf8(result.standardOutput).trimmed();
            else if (!result.started || result.crashed || result.exitCode != 1)
                self.failWith(readKey, result); // exit code 1 just means "not set"
        });
    }
    operation.addAction([identity](ScriptedGitOperation &self) {
        if (!identity->isComplete()) {
            self.failWith(UserFacingError{UserFacingError::Kind::IdentityMissing, serviceText("Tell GitEase who you are"),
                                          serviceText("Each snapshot records who made it, but your name and email aren't set yet."),
                                          serviceText("Enter your name and email, then save the snapshot again."), {}});
        }
    });
}

// Commits exactly `paths` with `message`. The message goes through a file because stdin
// carries the path list. If there turns out to be nothing to save, fails with NotAllowed.
void addCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                    const QStringList &paths)
{
    auto messageDir = std::make_shared<QTemporaryDir>();
    operation.addAction([messageDir, message, root, paths](ScriptedGitOperation &self) {
        const QString messagePath = messageDir->filePath(QStringLiteral("message.txt"));
        QFile messageFile(messagePath);
        if (!messageDir->isValid() || !messageFile.open(QIODevice::WriteOnly)
            || messageFile.write(message.toUtf8()) < 0) {
            self.failWith(UserFacingError{UserFacingError::Kind::Unknown, serviceText("Couldn't save the snapshot"),
                                          serviceText("GitEase couldn't write a temporary file."),
                                          serviceText("Check that your disk isn't full, then try again."),
                                          messageFile.errorString()});
            return;
        }
        messageFile.close();
        const GitCommand commit = pathspecCommand(root, {QStringLiteral("commit"), QStringLiteral("--quiet"),
                                                         QStringLiteral("--file"), messagePath},
                                                  paths);
        // Capturing messageDir keeps the message file alive until git has read it.
        self.addCommand(commit, [commit, messageDir](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            const QString output = QString::fromUtf8(result.standardOutput) + result.standardError;
            if (result.exitCode == 1 && (output.contains(QLatin1StringView("nothing to commit"))
                                         || output.contains(QLatin1StringView("no changes added to commit")))) {
                step.failWith(notAllowed(serviceText("Nothing new to save"),
                                         serviceText("These files are already exactly like that."), {}));
                return;
            }
            step.failWith(commit, result);
        });
    });
}

} // namespace

GitService::GitService(GitExecutable executable, QObject *parent)
    : IGitBackend(parent)
    , m_executable(std::move(executable))
    , m_state(new RepositoryState(this))
    , m_queue(new OperationQueue(this))
{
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
    m_queue->enqueue(operation);
    return operation;
}

// ---- Projects ----

GitOperation *GitService::inspectFolder(const QString &folder,
                                        std::function<void(const FolderInspection &)> onResult)
{
    auto *operation = newOperation(tr("Checking the folder"));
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
    auto *operation = newOperation(tr("Starting to track the folder"));
    GitCommand command{{QStringLiteral("init")}, folder};
    command.readOnly = false;
    operation->addCommand(command);
    return enqueue(operation);
}

GitOperation *GitService::openRepository(const QString &root)
{
    const QString cleanRoot = QDir::cleanPath(root);
    auto *operation = newOperation(tr("Opening the project"));
    operation->addAction([this, cleanRoot](ScriptedGitOperation &) {
        m_state->open(cleanRoot, FileSystemProbe::isCaseSensitive(cleanRoot));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::closeRepository()
{
    m_queue->cancelAll();
    m_state->close();
}

GitOperation *GitService::refreshStatus()
{
    if (m_pendingRefresh && m_pendingRefresh->state() == GitOperation::State::Pending)
        return m_pendingRefresh;

    auto *operation = newOperation(tr("Looking for changes"));
    addStatusSteps(*operation);
    m_pendingRefresh = operation;
    return enqueue(operation);
}

void GitService::addStatusSteps(ScriptedGitOperation &operation)
{
    // The command is built when the step runs, so it always targets the repository open at that time.
    operation.addAction([this](ScriptedGitOperation &self) {
        if (!m_state->isOpen()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        GitCommand command{{QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("-z"),
                            QStringLiteral("--branch"), QStringLiteral("--untracked-files=all")},
                           root};
        self.addCommand(command, [this, command, root](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded()) {
                step.failWith(command, result);
                return;
            }
            std::optional<RepoStatus> status = parseStatus(result.standardOutput);
            if (!status) {
                step.failWith(GitErrorTranslator::unexpectedOutput(command, result));
                return;
            }
            if (m_state->root() != root)
                return; // a different project was opened meanwhile
            const bool hasSnapshot = status->hasFirstSnapshot();
            m_state->setStatus(std::move(*status));
            if (hasSnapshot && m_state->caseSensitive() == false)
                addCaseMismatchSteps(step, root);
        });
    });
}

void GitService::addCaseMismatchSteps(ScriptedGitOperation &operation, const QString &root)
{
    GitCommand listFiles{{QStringLiteral("ls-files"), QStringLiteral("-z")}, root};
    operation.addCommand(listFiles, [this, root](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded() || m_state->root() != root)
            return; // this check is a nice-to-have; never fail a refresh because of it
        QStringList tracked;
        for (const QByteArray &path : result.standardOutput.split('\0')) {
            if (!path.isEmpty())
                tracked.append(QString::fromUtf8(path));
        }
        m_state->setCaseMismatches(tracked.size() > kMaxCaseScanFiles ? QList<CaseMismatch>()
                                                                      : findCaseMismatches(root, tracked));
    });
}

// ---- Changed files ----

void GitService::replacePendingDiff(GitOperation *operation)
{
    if (m_pendingDiff && m_pendingDiff->state() == GitOperation::State::Pending)
        m_queue->removePending(m_pendingDiff); // the user moved on to another file
    m_pendingDiff = operation;
}

GitOperation *GitService::loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult)
{
    replacePendingDiff(nullptr);
    auto *operation = newOperation(tr("Preparing the preview"));
    const QString root = m_state->root();
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();
    operation->addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            self.finishEarly();
    });
    DiffLoader::addSteps(*operation, root, file, {hasSnapshot ? QStringLiteral("HEAD") : QString(), QString()},
                         std::move(onResult));
    m_pendingDiff = operation;
    return enqueue(operation);
}

GitOperation *GitService::saveSnapshot(const QString &message, const QList<FileChange> &files)
{
    const QString description = tr("Saving a snapshot");
    if (files.isEmpty()) {
        return enqueue(blockedOperation(description, notAllowed(tr("No files chosen"),
            tr("Tick at least one changed file to include in the snapshot."), {})));
    }
    if (message.trimmed().isEmpty()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Describe your snapshot"),
            tr("A short description helps you and your team find this snapshot later."),
            tr("Write what you changed, for example \"Finished chapter 3\"."))));
    }
    if (hasConflicts(files)) {
        return enqueue(blockedOperation(description, notAllowed(tr("Two people changed the same file"),
            tr("Some chosen files were changed by you and someone else at the same time."),
            tr("Decide which version to keep first, then save the snapshot."))));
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
    if (!toAdd.isEmpty())
        operation->addCommand(pathspecCommand(root, {QStringLiteral("add"), QStringLiteral("--all")}, toAdd));

    // 3. Commit only those paths; anything else stays as it is.
    addCommitSteps(*operation, root, message, toCommit);

    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::discardChanges(const QList<FileChange> &files)
{
    const QString description = tr("Discarding changes");
    if (files.isEmpty())
        return enqueue(blockedOperation(description, notAllowed(tr("No files chosen"), tr("Choose the files to discard."), {})));
    if (hasConflicts(files)) {
        return enqueue(blockedOperation(description, notAllowed(tr("Two people changed the same file"),
            tr("Changes can't be discarded while two versions of a file are waiting for a decision."),
            tr("Decide which version to keep first."))));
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
                self.failWith(UserFacingError{UserFacingError::Kind::FileInUse, tr("A file is in use"),
                                              tr("\"%1\" is open in another program.").arg(PathUtils::displayPath(file.path)),
                                              tr("Close the program using this file and try again."), {}});
                return;
            }
        }
    });

    // 2. Safety backup of everything, so this can be undone.
    SafetyPoints::addCreateSteps(*operation, root, QStringLiteral("discard"));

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
                    self.failWith(UserFacingError{UserFacingError::Kind::FileInUse, tr("A file couldn't be removed"),
                                                  tr("\"%1\" couldn't be removed. It may be open in another program.")
                                                      .arg(PathUtils::displayPath(path)),
                                                  tr("Close the program using this file and try again. "
                                                     "A backup of it was saved before anything changed."),
                                                  {}});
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
    auto *operation = newOperation(tr("Recording renamed files"));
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

GitOperation *GitService::loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult)
{
    auto *operation = newOperation(tr("Loading the timeline"));
    const QString root = m_state->root();
    if (!m_state->status().hasFirstSnapshot()) {
        operation->addAction([onResult](ScriptedGitOperation &) { onResult({}); });
        return enqueue(operation);
    }

    struct Collected {
        QList<VersionTip> versions;
        QString currentVersion;
        bool hasRemote = false;
        QList<Snapshot> snapshots;
        QSet<QString> notUploaded;
    };
    auto collected = std::make_shared<Collected>();

    const GitCommand listVersions{versionTipArguments(), root};
    operation->addCommand(listVersions, [collected, listVersions](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(listVersions, result);
        else
            collected->versions = parseVersionTips(result.standardOutput);
    });

    GitCommand current{{QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("--short"), QStringLiteral("HEAD")}, root};
    operation->addCommand(current, [collected](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded()) // fails when viewing an old snapshot directly; that's fine
            collected->currentVersion = QString::fromUtf8(result.standardOutput).trimmed();
    });

    GitCommand remotes{{QStringLiteral("remote")}, root};
    operation->addCommand(remotes, [collected](ScriptedGitOperation &, const GitResult &result) {
        collected->hasRemote = result.succeeded() && !result.standardOutput.trimmed().isEmpty();
    });

    const QStringList revisions = allVersions ? QStringList{QStringLiteral("--branches"), QStringLiteral("HEAD")}
                                              : QStringList{QStringLiteral("--first-parent"), QStringLiteral("HEAD")};
    QStringList logArguments{QStringLiteral("log"), QStringLiteral("--date-order"),
                             QStringLiteral("--max-count=%1").arg(kMaxTimelineSnapshots)};
    logArguments += logFormatArguments();
    logArguments += revisions;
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

    operation->addAction([collected, allVersions, onResult](ScriptedGitOperation &) {
        QList<VersionTip> versions = collected->versions;
        if (!allVersions) {
            versions.removeIf([&](const VersionTip &tip) { return tip.name != collected->currentVersion; });
        }
        onResult(buildTimeline(collected->snapshots, versions, collected->currentVersion, collected->notUploaded));
    });
    return enqueue(operation);
}

GitOperation *GitService::loadSnapshotFiles(const Snapshot &snapshot,
                                            std::function<void(const QList<FileChange> &)> onResult)
{
    auto *operation = newOperation(tr("Loading the snapshot"));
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
        onResult(*files);
    });
    return enqueue(operation);
}

GitOperation *GitService::loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult)
{
    replacePendingDiff(nullptr);
    auto *operation = newOperation(tr("Preparing the preview"));
    const DiffLoader::Revisions revisions{snapshot.parents.isEmpty() ? QString() : snapshot.parents.first(), snapshot.id};
    DiffLoader::addSteps(*operation, m_state->root(), file, revisions, std::move(onResult));
    m_pendingDiff = operation;
    return enqueue(operation);
}

GitOperation *GitService::restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path)
{
    const QString description = tr("Restoring a file");
    if (path.isEmpty() || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, notAllowed(tr("No file chosen"), tr("Choose a file to restore."), {})));

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    addIdentityCheckSteps(*operation, root);
    SafetyPoints::addCreateSteps(*operation, root, QStringLiteral("restore"));
    operation->addCommand(pathspecCommand(root, {QStringLiteral("restore"), QStringLiteral("--source=") + snapshot.id,
                                                 QStringLiteral("--staged"), QStringLiteral("--worktree")},
                                          {path}));
    addCommitSteps(*operation, root,
                   tr("Restored \"%1\" to how it was in \"%2\"").arg(path, snapshot.subject), {path});
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Identity ----

GitOperation *GitService::readIdentity(std::function<void(const Identity &)> onResult)
{
    auto *operation = newOperation(tr("Reading your name"));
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
        return enqueue(blockedOperation(tr("Saving your name"), notAllowed(tr("Name and email needed"),
            tr("Both your name and your email are needed."), {})));
    }
    auto *operation = newOperation(tr("Saving your name"));
    const bool global = forAllProjects || !m_state->isOpen();
    const QString folder = m_state->isOpen() ? m_state->root() : QDir::homePath();
    const QList<std::pair<QString, QString>> values{{QStringLiteral("user.name"), identity.name.trimmed()},
                                                    {QStringLiteral("user.email"), identity.email.trimmed()}};
    for (const auto &[key, value] : values) {
        GitCommand writeKey{{QStringLiteral("config"), global ? QStringLiteral("--global") : QStringLiteral("--local"),
                          key, value},
                         folder};
        writeKey.readOnly = false;
        operation->addCommand(writeKey);
    }
    return enqueue(operation);
}

} // namespace gitease::core
