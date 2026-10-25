#include "core/safety/SafetyPoints.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/service/GitOperation.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace gitease::core::SafetyPoints {
namespace {

constexpr QLatin1StringView kMessageMarker("GitEase|");

struct BackupState {
    QString headCommit;
    QString tree;
    QString indexCommit;
    QString commit;
    std::unique_ptr<QTemporaryDir> tempDir;
    QString indexPath;
};

QString firstLine(const QByteArray &output)
{
    return QString::fromUtf8(output).section(QLatin1Char('\n'), 0, 0).trimmed();
}

GitCommand command(const QString &root, QStringList arguments, const QString &indexPath = {})
{
    GitCommand cmd{std::move(arguments), root};
    cmd.readOnly = false;
    if (!indexPath.isEmpty())
        cmd.extraEnvironment.insert(QStringLiteral("GIT_INDEX_FILE"), indexPath);
    return cmd;
}

// GitEase is the author of its own safety commits, so they work before the user set a name.
void setGitEaseIdentity(GitCommand &cmd)
{
    for (const char *prefix : {"GIT_AUTHOR", "GIT_COMMITTER"}) {
        cmd.extraEnvironment.insert(QLatin1StringView(prefix) + QStringLiteral("_NAME"), QStringLiteral("GitEase"));
        cmd.extraEnvironment.insert(QLatin1StringView(prefix) + QStringLiteral("_EMAIL"), QStringLiteral("gitease@localhost"));
    }
}

QString kindKey(PutAsideEntry::Kind kind)
{
    return kind == PutAsideEntry::Kind::PutAside ? QStringLiteral("put-aside") : QStringLiteral("backup");
}

// Points a new, never-before-used ref at `commit` (the empty old value makes git refuse to overwrite).
void addStoreRefSteps(ScriptedGitOperation &operation, const QString &root, const QString &ref,
                      std::shared_ptr<QString> commit, std::shared_ptr<QString> createdRef)
{
    operation.addAction([root, ref, commit, createdRef](ScriptedGitOperation &op) {
        const GitCommand updateRef = command(root, {QStringLiteral("update-ref"), QStringLiteral("-m"),
                                                    QStringLiteral("GitEase"), ref, *commit, QString()});
        op.addCommand(updateRef, [ref, createdRef, updateRef](ScriptedGitOperation &op2, const GitResult &result) {
            if (!result.succeeded()) {
                op2.failWith(updateRef, result);
                return;
            }
            if (createdRef)
                *createdRef = ref;
        });
    });
}

} // namespace

QString makeRefName(const QString &action, const QDateTime &when, PutAsideEntry::Kind kind)
{
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9-]+"));
    QString safeAction = action.toLower();
    safeAction.replace(unsafe, QStringLiteral("-"));
    const QString prefix = kind == PutAsideEntry::Kind::PutAside ? kAsidePrefix : kRefPrefix;
    return prefix + when.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('-')
           + QString::number(QRandomGenerator::global()->bounded(0x10000), 16) + QLatin1Char('-') + safeAction;
}

QString makeMessage(PutAsideEntry::Kind kind, const QString &reason, const QString &versionName)
{
    return kMessageMarker + kindKey(kind) + QLatin1Char('|') + reason + QLatin1Char('|') + versionName;
}

QStringList listArguments()
{
    // Newest first. Times are whole seconds, so ties go by the name, which carries milliseconds;
    // otherwise keeping only the newest backups could drop the newest of two made in one second.
    return {QStringLiteral("for-each-ref"), QStringLiteral("--sort=-refname"), QStringLiteral("--sort=-creatordate"),
            QStringLiteral("--format=%(refname)%00%(objectname)%00%(creatordate:unix)%00%(parent)%00%(contents:subject)"),
            kAsidePrefix, kRefPrefix};
}

QList<PutAsideEntry> parseEntries(const QByteArray &output)
{
    QList<PutAsideEntry> entries;
    for (const QByteArray &line : output.split('\n')) {
        const QList<QByteArray> fields = line.split('\0');
        if (fields.size() < 5)
            continue;
        PutAsideEntry entry;
        entry.ref = QString::fromUtf8(fields[0]);
        entry.kind = entry.ref.startsWith(kAsidePrefix) ? PutAsideEntry::Kind::PutAside : PutAsideEntry::Kind::Backup;
        entry.id = QString::fromLatin1(fields[1]);
        entry.when = QDateTime::fromSecsSinceEpoch(fields[2].toLongLong());
        const QStringList parents = QString::fromLatin1(fields[3]).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        // Only stash-like commits (a snapshot plus an index commit) can be brought back.
        if (parents.size() >= 2)
            entry.baseId = parents.first();

        // Stash adds "On <version>: " in front of our message.
        const QString subject = QString::fromUtf8(fields.mid(4).join('\0'));
        const qsizetype marker = subject.indexOf(kMessageMarker);
        if (marker >= 0) {
            const QStringList parts = subject.mid(marker + kMessageMarker.size()).split(QLatin1Char('|'));
            entry.reason = parts.value(1);
            entry.versionName = parts.value(2);
        }
        entries.append(entry);
    }
    return entries;
}

namespace {

/// Records the whole folder as a backup commit into `state` (commit, headCommit, indexCommit) without
/// pointing any ref at it.
void addBackupCommitSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                          const QString &versionName, std::shared_ptr<BackupState> state)
{
    auto commit = std::make_shared<QString>();

    // 1. Current snapshot, if any (a brand-new project has none yet).
    const GitCommand head = command(repositoryRoot, {QStringLiteral("rev-parse"), QStringLiteral("--verify"),
                                                     QStringLiteral("-q"), QStringLiteral("HEAD^{commit}")});
    operation.addCommand(head, [state, head](ScriptedGitOperation &op, const GitResult &result) {
        if (result.succeeded())
            state->headCommit = firstLine(result.standardOutput);
        else if (!result.started || result.crashed || result.exitCode != 1)
            op.failWith(head, result);
    });

    // 2. A private copy of the index, so hashing only needs to look at files that changed.
    const GitCommand indexLocation = command(repositoryRoot, {QStringLiteral("rev-parse"),
                                                              QStringLiteral("--git-path"), QStringLiteral("index")});
    operation.addCommand(indexLocation, [state, commit, repositoryRoot, reason, versionName,
                                         indexLocation](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded()) {
            op.failWith(indexLocation, result);
            return;
        }
        state->tempDir = std::make_unique<QTemporaryDir>();
        if (!state->tempDir->isValid()) {
            op.failWith(problem(UserFacingError::Kind::Unknown,
                                QStringLiteral("err_backupFolderFailed"), {},
                                state->tempDir->errorString()));
            return;
        }
        state->indexPath = state->tempDir->filePath(QStringLiteral("index"));
        const QString realIndex = QDir(repositoryRoot).absoluteFilePath(firstLine(result.standardOutput));
        if (QFile::exists(realIndex) && QFile::copy(realIndex, state->indexPath)) {
            // The copy keeps the index's own time. Git trusts a file's size and time only when they are
            // older than the index; with a fresh time a file edited in the same second at the same
            // size would look unchanged, and the backup would keep the old content (best effort:
            // without the copy git simply hashes more).
            QFile copy(state->indexPath);
            if (!copy.open(QIODevice::ReadWrite)
                || !copy.setFileTime(QFileInfo(realIndex).lastModified(), QFileDevice::FileModificationTime))
                QFile::remove(state->indexPath);
        }

        // 3. Record the whole project folder into the temporary index and turn it into a tree.
        op.addCommand(command(repositoryRoot, {QStringLiteral("add"), QStringLiteral("--all")}, state->indexPath));
        const GitCommand writeTree = command(repositoryRoot, {QStringLiteral("write-tree")}, state->indexPath);
        op.addCommand(writeTree, [state, writeTree](ScriptedGitOperation &op2, const GitResult &treeResult) {
            if (!treeResult.succeeded())
                op2.failWith(writeTree, treeResult);
            else
                state->tree = firstLine(treeResult.standardOutput);
        });

        // 4. With a snapshot to build on, make it stash-like: an index commit (the snapshot's own files)
        //    as second parent, so `git stash apply` can bring it back later.
        op.addAction([state, repositoryRoot](ScriptedGitOperation &op2) {
            if (state->headCommit.isEmpty())
                return;
            GitCommand indexCommit = command(repositoryRoot, {QStringLiteral("commit-tree"),
                                                              state->headCommit + QStringLiteral("^{tree}"),
                                                              QStringLiteral("-p"), state->headCommit,
                                                              QStringLiteral("-m"), QStringLiteral("GitEase index")});
            setGitEaseIdentity(indexCommit);
            op2.addCommand(indexCommit, [state, indexCommit](ScriptedGitOperation &op3, const GitResult &indexResult) {
                if (!indexResult.succeeded())
                    op3.failWith(indexCommit, indexResult);
                else
                    state->indexCommit = firstLine(indexResult.standardOutput);
            });
        });

        // 5. The backup commit itself.
        op.addAction([state, commit, repositoryRoot, reason, versionName](ScriptedGitOperation &op2) {
            QStringList args{QStringLiteral("commit-tree"), state->tree};
            if (!state->headCommit.isEmpty())
                args << QStringLiteral("-p") << state->headCommit << QStringLiteral("-p") << state->indexCommit;
            args << QStringLiteral("-m") << makeMessage(PutAsideEntry::Kind::Backup, reason, versionName);
            GitCommand commitTree = command(repositoryRoot, args);
            setGitEaseIdentity(commitTree);
            op2.addCommand(commitTree, [state, commit, commitTree](ScriptedGitOperation &op3, const GitResult &commitResult) {
                state->tempDir.reset();
                if (!commitResult.succeeded())
                    op3.failWith(commitTree, commitResult);
                else
                    state->commit = *commit = firstLine(commitResult.standardOutput);
            });
        });
    });
}

void addCreateStepsAt(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                      const QString &versionName, const QString &ref, std::shared_ptr<QString> createdRef)
{
    auto state = std::make_shared<BackupState>();
    addBackupCommitSteps(operation, repositoryRoot, reason, versionName, state);
    auto commit = std::make_shared<QString>();
    operation.addAction([state, commit](ScriptedGitOperation &) { *commit = state->commit; });
    addStoreRefSteps(operation, repositoryRoot, ref, commit, createdRef);
}

/// Paths in NUL-separated git output.
QSet<QString> nulPaths(const QByteArray &output)
{
    QSet<QString> paths;
    for (const QByteArray &path : output.split('\0')) {
        if (!path.isEmpty())
            paths.insert(QString::fromUtf8(path));
    }
    return paths;
}

/// Builds `previous`'s kept files into the backup `state` just made, when that loses nothing, and
/// sets `folded`; `chosen` ends as the commit to keep, folded or not.
void addFoldSteps(ScriptedGitOperation &operation, const QString &root, const QString &reason, const QString &versionName,
                  const PutAsideEntry &previous, std::shared_ptr<BackupState> state, std::shared_ptr<QString> chosen,
                  std::shared_ptr<bool> folded)
{
    operation.addAction([root, reason, versionName, previous, state, chosen, folded](ScriptedGitOperation &op) {
        *chosen = state->commit;
        if (state->headCommit.isEmpty() || state->headCommit != previous.baseId || state->indexCommit.isEmpty())
            return;
        auto changedNow = std::make_shared<std::optional<QSet<QString>>>();
        auto keptBefore = std::make_shared<std::optional<QSet<QString>>>();
        auto differ = std::make_shared<std::optional<QSet<QString>>>();
        const auto compare = [&op, root](const QString &from, const QString &to, std::shared_ptr<std::optional<QSet<QString>>> into) {
            op.addCommand(command(root, {QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"),
                                         QStringLiteral("--name-only"), QStringLiteral("--no-renames"), from, to}),
                          [into](ScriptedGitOperation &, const GitResult &result) {
                              if (result.succeeded())
                                  *into = nulPaths(result.standardOutput);
                          });
        };
        compare(state->headCommit, state->commit, changedNow);
        compare(state->headCommit, previous.id, keptBefore);
        compare(previous.id, state->commit, differ);
        op.addAction([root, reason, versionName, previous, state, chosen, folded, changedNow, keptBefore,
                      differ](ScriptedGitOperation &op2) {
            if (!*changedNow || !*keptBefore || !*differ)
                return;
            const std::optional<QSet<QString>> take = foldFromPrevious(**keptBefore, **changedNow, **differ);
            if (!take)
                return;
            if (take->isEmpty()) {
                *folded = true;
                return;
            }
            auto tempDir = std::make_shared<QTemporaryDir>();
            if (!tempDir->isValid())
                return;
            const QString indexPath = tempDir->filePath(QStringLiteral("index"));
            auto lines = std::make_shared<QByteArray>();
            op2.addCommand(command(root, {QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), previous.id}),
                           [take, lines](ScriptedGitOperation &, const GitResult &result) {
                               if (!result.succeeded())
                                   return;
                               QSet<QString> missing = *take;
                               for (const QByteArray &entry : result.standardOutput.split('\0')) {
                                   const qsizetype tab = entry.indexOf('\t');
                                   if (tab < 0)
                                       continue;
                                   const QString path = QString::fromUtf8(entry.mid(tab + 1));
                                   if (missing.remove(path))
                                       *lines += entry + '\0';
                               }
                               for (const QString &gone : std::as_const(missing))
                                   *lines += "0 0000000000000000000000000000000000000000\t" + gone.toUtf8() + '\0';
                           });
            op2.addAction([root, reason, versionName, state, chosen, folded, tempDir, indexPath, lines](ScriptedGitOperation &op3) {
                if (lines->isEmpty())
                    return;
                auto tree = std::make_shared<QString>();
                auto intact = std::make_shared<bool>(true);
                const auto keepGoing = [intact](ScriptedGitOperation &, const GitResult &result) {
                    if (!result.succeeded())
                        *intact = false;
                };
                op3.addCommand(command(root, {QStringLiteral("read-tree"), state->commit}, indexPath), keepGoing);
                GitCommand update = command(root, {QStringLiteral("update-index"), QStringLiteral("-z"), QStringLiteral("--index-info")}, indexPath);
                update.standardInput = *lines;
                op3.addCommand(update, keepGoing);
                op3.addCommand(command(root, {QStringLiteral("write-tree")}, indexPath),
                               [tree, intact](ScriptedGitOperation &, const GitResult &result) {
                                   if (result.succeeded() && *intact)
                                       *tree = firstLine(result.standardOutput);
                               });
                op3.addAction([root, reason, versionName, state, chosen, folded, tempDir, tree](ScriptedGitOperation &op4) {
                    if (tree->isEmpty())
                        return;
                    GitCommand commitTree = command(root, {QStringLiteral("commit-tree"), *tree, QStringLiteral("-p"), state->headCommit,
                                                           QStringLiteral("-p"), state->indexCommit, QStringLiteral("-m"),
                                                           makeMessage(PutAsideEntry::Kind::Backup, reason, versionName)});
                    setGitEaseIdentity(commitTree);
                    op4.addCommand(commitTree, [chosen, folded, tempDir](ScriptedGitOperation &, const GitResult &result) {
                        if (!result.succeeded())
                            return;
                        *chosen = firstLine(result.standardOutput);
                        *folded = true;
                    });
                });
            });
        });
    });
}

} // namespace

void addCreateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                    const QString &versionName, std::shared_ptr<QString> createdRef)
{
    addCreateStepsAt(operation, repositoryRoot, reason, versionName,
                     makeRefName(reason, QDateTime::currentDateTime()), std::move(createdRef));
}

std::optional<PutAsideEntry> foldTarget(const QList<PutAsideEntry> &entries, const QString &reason,
                                        const QString &versionName, const QDateTime &now)
{
    const PutAsideEntry *newest = nullptr;
    for (const PutAsideEntry &entry : entries) {
        if (entry.kind == PutAsideEntry::Kind::Backup && (!newest || entry.when > newest->when))
            newest = &entry;
    }
    if (!newest || newest->reason != reason || newest->versionName != versionName || !newest->canBringBack())
        return std::nullopt;
    const qint64 age = newest->when.secsTo(now);
    if (age < 0 || age > kFoldSeconds)
        return std::nullopt;
    return *newest;
}

std::optional<QSet<QString>> foldFromPrevious(const QSet<QString> &keptBefore, const QSet<QString> &changedNow,
                                              const QSet<QString> &differ)
{
    QSet<QString> take;
    for (const QString &path : keptBefore) {
        if (!changedNow.contains(path))
            take.insert(path);
        else if (differ.contains(path))
            return std::nullopt;
    }
    return take;
}

void addCreateFoldingSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, const PutAsideEntry &previous, std::shared_ptr<QString> createdRef)
{
    auto state = std::make_shared<BackupState>();
    auto chosen = std::make_shared<QString>();
    auto folded = std::make_shared<bool>(false);
    addBackupCommitSteps(operation, repositoryRoot, reason, versionName, state);
    addFoldSteps(operation, repositoryRoot, reason, versionName, previous, state, chosen, folded);
    addStoreRefSteps(operation, repositoryRoot, makeRefName(reason, QDateTime::currentDateTime()), chosen, std::move(createdRef));
    operation.addAction([repositoryRoot, previous, folded](ScriptedGitOperation &op) {
        if (!*folded)
            return;
        op.addCommand(command(repositoryRoot, {QStringLiteral("update-ref"), QStringLiteral("-d"), previous.ref, previous.id}),
                      [](ScriptedGitOperation &, const GitResult &) {});
    });
}

QList<PutAsideEntry> foldForTimeline(const QList<PutAsideEntry> &entries)
{
    QList<PutAsideEntry> folded;
    QHash<QString, qsizetype> newestOf;
    for (const PutAsideEntry &entry : entries) {
        const QString key = QString::number(int(entry.kind)) + QLatin1Char('|') + entry.baseId;
        const auto found = newestOf.constFind(key);
        if (found == newestOf.cend()) {
            newestOf.insert(key, folded.size());
            folded.append(entry);
            folded.last().foldedCount = 0;
            continue;
        }
        PutAsideEntry &kept = folded[*found];
        ++kept.foldedCount;
        if (entry.when > kept.when) {
            const int count = kept.foldedCount;
            kept = entry;
            kept.foldedCount = count;
        }
    }
    return folded;
}

void addKeepStateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &ref)
{
    operation.addCommand(command(repositoryRoot, {QStringLiteral("update-ref"), QStringLiteral("-d"), ref}),
                         [](ScriptedGitOperation &, const GitResult &) {});
    addCreateStepsAt(operation, repositoryRoot, QStringLiteral("pending"), {}, ref, {});
}

void addKeepSnapshotsSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, const QString &base, const QString &tip)
{
    auto indexCommit = std::make_shared<QString>();
    GitCommand index = command(repositoryRoot, {QStringLiteral("commit-tree"), base + QStringLiteral("^{tree}"), QStringLiteral("-p"), base,
                                                QStringLiteral("-m"), QStringLiteral("GitEase index")});
    setGitEaseIdentity(index);
    operation.addCommand(index, [indexCommit, index](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            op.failWith(index, result);
        else
            *indexCommit = firstLine(result.standardOutput);
    });
    auto commit = std::make_shared<QString>();
    operation.addAction([repositoryRoot, reason, versionName, base, tip, indexCommit, commit](ScriptedGitOperation &op) {
        GitCommand backup = command(repositoryRoot, {QStringLiteral("commit-tree"), tip + QStringLiteral("^{tree}"), QStringLiteral("-p"), base,
                                                     QStringLiteral("-p"), *indexCommit, QStringLiteral("-m"),
                                                     makeMessage(PutAsideEntry::Kind::Backup, reason, versionName)});
        setGitEaseIdentity(backup);
        op.addCommand(backup, [commit, backup](ScriptedGitOperation &op2, const GitResult &result) {
            if (!result.succeeded())
                op2.failWith(backup, result);
            else
                *commit = firstLine(result.standardOutput);
        });
    });
    addStoreRefSteps(operation, repositoryRoot, makeRefName(reason, QDateTime::currentDateTime()), commit, {});
}

QByteArray hiddenFiles(const QByteArray &lsFilesVerbose)
{
    QByteArray hidden;
    for (const QByteArray &entry : lsFilesVerbose.split('\0')) {
        if (entry.size() < 3 || entry.at(1) != ' ')
            continue;
        const char tag = entry.at(0);
        if (tag == 'S' || (tag >= 'a' && tag <= 'z')) {
            hidden += entry.mid(2);
            hidden += '\0';
        }
    }
    return hidden;
}

void addRevealHiddenFilesSteps(ScriptedGitOperation &operation, const QString &repositoryRoot)
{
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--bool"), QStringLiteral("core.sparseCheckout")}, repositoryRoot},
                         [repositoryRoot](ScriptedGitOperation &self, const GitResult &sparse) {
                             if (sparse.succeeded() && firstLine(sparse.standardOutput) == QLatin1StringView("true"))
                                 return;
                             const GitCommand list{{QStringLiteral("ls-files"), QStringLiteral("-v"), QStringLiteral("-z")}, repositoryRoot};
                             self.addCommand(list, [repositoryRoot](ScriptedGitOperation &step, const GitResult &result) {
                                 const QByteArray hidden = result.succeeded() ? hiddenFiles(result.standardOutput) : QByteArray();
                                 if (hidden.isEmpty())
                                     return;
                                 // With --stdin git applies only the last of these flags, so each gets its own run.
                                 for (const QString &flag : {QStringLiteral("--no-skip-worktree"), QStringLiteral("--no-assume-unchanged")}) {
                                     GitCommand reveal = command(repositoryRoot, {QStringLiteral("update-index"), flag, QStringLiteral("-z"),
                                                                                  QStringLiteral("--stdin")});
                                     reveal.standardInput = hidden;
                                     step.addCommand(reveal, [](ScriptedGitOperation &, const GitResult &) {});
                                 }
                             });
                         });
}

void addPutAsideSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                      const QString &versionName, std::shared_ptr<QString> createdRef, const QStringList &paths)
{
    // A hidden file would stay behind in the folder and then block the move that follows.
    addRevealHiddenFilesSteps(operation, repositoryRoot);

    auto stashBefore = std::make_shared<QString>();
    auto commit = std::make_shared<QString>();
    const GitCommand topStash = command(repositoryRoot, {QStringLiteral("rev-parse"), QStringLiteral("-q"),
                                                         QStringLiteral("--verify"), QStringLiteral("refs/stash")});

    // 1. Remember the user's own newest stash entry (if any) so ours can be told apart.
    operation.addCommand(topStash, [stashBefore](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded())
            *stashBefore = firstLine(result.standardOutput);
    });

    // 2. Git's stash moves tracked and new files out of the folder in one step.
    GitCommand push = command(repositoryRoot, {QStringLiteral("stash"), QStringLiteral("push"),
                                               QStringLiteral("--include-untracked"), QStringLiteral("--message"),
                                               makeMessage(PutAsideEntry::Kind::PutAside, reason, versionName)});
    if (!paths.isEmpty()) {
        push.arguments << QStringLiteral("--pathspec-from-file=-") << QStringLiteral("--pathspec-file-nul");
        push.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
        push.standardInput = paths.join(QChar(u'\0')).toUtf8() + '\0';
    }
    setGitEaseIdentity(push);
    operation.addCommand(push);

    // 3. Take our entry out of the stash list into GitEase's own ref.
    operation.addCommand(topStash, [stashBefore, commit, repositoryRoot, createdRef, reason](ScriptedGitOperation &op,
                                                                                          const GitResult &result) {
        const QString top = result.succeeded() ? firstLine(result.standardOutput) : QString();
        if (top.isEmpty() || top == *stashBefore)
            return; // nothing was unsaved
        *commit = top;
        addStoreRefSteps(op, repositoryRoot, makeRefName(reason, QDateTime::currentDateTime(), PutAsideEntry::Kind::PutAside),
                         commit, createdRef);
        op.addCommand(command(repositoryRoot, {QStringLiteral("stash"), QStringLiteral("drop"), QStringLiteral("-q"),
                                               QStringLiteral("stash@{0}")}),
                      [](ScriptedGitOperation &, const GitResult &) {}); // leaving it listed would be harmless
    });
}

void addPutAsideAgainSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, std::shared_ptr<QString> keptRef)
{
    auto newer = std::make_shared<QString>();
    addPutAsideSteps(operation, repositoryRoot, reason, versionName, newer);
    operation.addAction([repositoryRoot, reason, versionName, keptRef, newer](ScriptedGitOperation &op) {
        if (newer->isEmpty())
            return; // the folder already matches the snapshot again
        if (keptRef->isEmpty()) {
            *keptRef = *newer;
            return;
        }
        const QString older = *keptRef;
        // The older work goes back onto the folder, which matches its snapshot, so nothing can clash.
        const GitCommand apply = command(repositoryRoot, {QStringLiteral("stash"), QStringLiteral("apply"), older});
        op.addCommand(apply, [apply](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded())
                step.failWith(apply, result);
        });
        // The files changed meanwhile then take their newest content, kept or new.
        auto lay = [repositoryRoot](ScriptedGitOperation &step, const QString &source, const QByteArray &zeroList) {
            if (zeroList.isEmpty())
                return;
            GitCommand restore = command(repositoryRoot, {QStringLiteral("restore"), QStringLiteral("--source=") + source,
                                                          QStringLiteral("--worktree"), QStringLiteral("--pathspec-from-file=-"),
                                                          QStringLiteral("--pathspec-file-nul")});
            restore.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
            restore.standardInput = zeroList;
            step.addCommand(restore, [restore](ScriptedGitOperation &next, const GitResult &result) {
                if (!result.succeeded())
                    next.failWith(restore, result);
            });
        };
        const GitCommand changed{{QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"), QStringLiteral("--no-renames"),
                                  QStringLiteral("HEAD"), *newer},
                                 repositoryRoot};
        op.addCommand(changed, [lay, newer](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                lay(step, *newer, result.standardOutput);
        });
        const GitCommand added{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("--name-only"),
                                *newer + QStringLiteral("^3")},
                               repositoryRoot};
        op.addCommand(added, [lay, newer](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded()) // fails when nothing new was kept
                lay(step, *newer + QStringLiteral("^3"), result.standardOutput);
        });
        // Both are inside the one put aside next, so they go.
        auto combined = std::make_shared<QString>();
        addPutAsideSteps(op, repositoryRoot, reason, versionName, combined);
        op.addAction([repositoryRoot, keptRef, newer, older, combined](ScriptedGitOperation &step) {
            if (combined->isEmpty())
                return;
            for (const QString &ref : {older, *newer})
                step.addCommand(command(repositoryRoot, {QStringLiteral("update-ref"), QStringLiteral("-d"), ref}));
            *keptRef = *combined;
        });
    });
}

namespace {

/// One path of a tree as git lists it; an all-zero mode means the path is absent on that side.
struct TreeRecord {
    QByteArray mode;
    QByteArray sha;
    QString path;
};

/// A path the kept work changed: the snapshot's side and the kept side.
struct ChangeRecord {
    TreeRecord before;
    TreeRecord after;
};

/// Everything splitting one entry needs between its steps.
struct SplitWork {
    QTemporaryDir dir;
    QList<ChangeRecord> changes;
    QList<TreeRecord> untracked;
    QString indexCommit;
    QString takenTree;
    QString restTree;
    QString takenUntracked;
    QString restUntracked;
};

QList<ChangeRecord> parseRawDiff(const QByteArray &output)
{
    QList<ChangeRecord> records;
    const QList<QByteArray> fields = output.split('\0');
    for (qsizetype i = 0; i + 1 < fields.size(); i += 2) {
        if (!fields[i].startsWith(':'))
            break;
        const QList<QByteArray> parts = fields[i].mid(1).split(' ');
        if (parts.size() < 5)
            break;
        const QString path = QString::fromUtf8(fields[i + 1]);
        records.append(ChangeRecord{TreeRecord{parts[0], parts[2], path}, TreeRecord{parts[1], parts[3], path}});
    }
    return records;
}

QList<TreeRecord> parseTreeListing(const QByteArray &output)
{
    QList<TreeRecord> records;
    for (const QByteArray &field : output.split('\0')) {
        const qsizetype tab = field.indexOf('\t');
        if (tab < 0)
            continue;
        const QList<QByteArray> meta = field.left(tab).split(' ');
        if (meta.size() >= 3)
            records.append(TreeRecord{meta[0], meta[2], QString::fromUtf8(field.mid(tab + 1))});
    }
    return records;
}

bool isAbsent(const TreeRecord &record)
{
    return record.mode.count('0') == record.mode.size();
}

/// A record for `git update-index -z --index-info`: sets the path, or removes it when absent.
QByteArray indexInfo(const TreeRecord &record)
{
    if (isAbsent(record))
        return QByteArrayLiteral("0 ") + QByteArray(record.sha.size(), '0') + '\t' + record.path.toUtf8() + '\0';
    return record.mode + ' ' + record.sha + '\t' + record.path.toUtf8() + '\0';
}

/// Fills a scratch index from `start` (nothing when empty), applies `records`, and writes the tree.
void addTreeSteps(ScriptedGitOperation &operation, const QString &root, const QString &index, const QString &start,
                  const QByteArray &records, QString *tree)
{
    operation.addCommand(command(root, start.isEmpty() ? QStringList{QStringLiteral("read-tree"), QStringLiteral("--empty")}
                                                       : QStringList{QStringLiteral("read-tree"), start},
                                 index));
    if (!records.isEmpty()) {
        GitCommand update = command(root, {QStringLiteral("update-index"), QStringLiteral("-z"), QStringLiteral("--index-info")}, index);
        update.standardInput = records;
        operation.addCommand(update);
    }
    const GitCommand writeTree = command(root, {QStringLiteral("write-tree")}, index);
    operation.addCommand(writeTree, [tree, writeTree](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            op.failWith(writeTree, result);
        else
            *tree = firstLine(result.standardOutput);
    });
}

/// Runs `commit-tree` with GitEase as the author and stores the new commit's id.
void addCommitTreeSteps(ScriptedGitOperation &operation, const QString &root, QStringList arguments,
                        const QDateTime &when, QString *commit)
{
    GitCommand commitTree = command(root, std::move(arguments));
    setGitEaseIdentity(commitTree);
    if (when.isValid()) {
        const QString date = QLatin1Char('@') + QString::number(when.toSecsSinceEpoch()) + QStringLiteral(" +0000");
        commitTree.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_DATE"), date);
        commitTree.extraEnvironment.insert(QStringLiteral("GIT_COMMITTER_DATE"), date);
    }
    operation.addCommand(commitTree, [commit, commitTree](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            op.failWith(commitTree, result);
        else
            *commit = firstLine(result.standardOutput);
    });
}

} // namespace

void addSplitSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const PutAsideEntry &entry,
                   const QSet<QString> &take, const QSet<QString> &remove, std::shared_ptr<Split> split)
{
    auto work = std::make_shared<SplitWork>();
    const QString root = repositoryRoot;
    const GitCommand changed{{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("--no-renames"),
                              QStringLiteral("--no-commit-id"), entry.baseId, entry.id},
                             root};
    operation.addCommand(changed, [work, changed](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            op.failWith(changed, result);
        else
            work->changes = parseRawDiff(result.standardOutput);
    });
    const QString untrackedCommit = entry.id + QStringLiteral("^3");
    const GitCommand hasUntracked{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                   untrackedCommit + QStringLiteral("^{commit}")},
                                  root};
    operation.addCommand(hasUntracked, [work, root, untrackedCommit](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            return;
        const GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), untrackedCommit}, root};
        op.addCommand(list, [work, list](ScriptedGitOperation &op2, const GitResult &listed) {
            if (!listed.succeeded())
                op2.failWith(list, listed);
            else
                work->untracked = parseTreeListing(listed.standardOutput);
        });
    });

    operation.addAction([work, root, entry, take, remove, split](ScriptedGitOperation &op) {
        if (!work->dir.isValid()) {
            op.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_backupFolderFailed"), {}, work->dir.errorString()));
            return;
        }
        const QString index = work->dir.filePath(QStringLiteral("index"));
        QByteArray takenRecords;
        QByteArray restRecords;
        bool restKeepsChanges = false;
        for (const ChangeRecord &change : std::as_const(work->changes)) {
            if (take.contains(change.after.path))
                takenRecords += indexInfo(change.after);
            if (remove.contains(change.after.path))
                restRecords += indexInfo(change.before);
            else
                restKeepsChanges = true;
        }
        QByteArray takenUntracked;
        QByteArray restUntracked;
        for (const TreeRecord &file : std::as_const(work->untracked)) {
            if (take.contains(file.path))
                takenUntracked += indexInfo(file);
            if (!remove.contains(file.path))
                restUntracked += indexInfo(file);
        }
        const bool anythingTaken = !takenRecords.isEmpty() || !takenUntracked.isEmpty();
        const bool anythingLeft = restKeepsChanges || !restUntracked.isEmpty();

        addCommitTreeSteps(op, root, {QStringLiteral("commit-tree"), entry.baseId + QStringLiteral("^{tree}"), QStringLiteral("-p"),
                                      entry.baseId, QStringLiteral("-m"), QStringLiteral("GitEase index")},
                           {}, &work->indexCommit);
        if (anythingTaken) {
            addTreeSteps(op, root, index, entry.baseId, takenRecords, &work->takenTree);
            if (!takenUntracked.isEmpty())
                addTreeSteps(op, root, index, {}, takenUntracked, &work->takenUntracked);
        }
        if (anythingLeft) {
            addTreeSteps(op, root, index, entry.id, restRecords, &work->restTree);
            if (!restUntracked.isEmpty())
                addTreeSteps(op, root, index, {}, restUntracked, &work->restUntracked);
        }
        op.addAction([work, root, entry, split, anythingTaken, anythingLeft](ScriptedGitOperation &op2) {
            for (QString *untracked : {&work->takenUntracked, &work->restUntracked}) {
                if (!untracked->isEmpty())
                    addCommitTreeSteps(op2, root, {QStringLiteral("commit-tree"), *untracked, QStringLiteral("-m"), QStringLiteral("GitEase new files")},
                                       {}, untracked);
            }
            op2.addAction([work, root, entry, split, anythingTaken, anythingLeft](ScriptedGitOperation &op3) {
                const QString message = makeMessage(entry.kind, entry.reason, entry.versionName);
                const auto stashArguments = [&](const QString &tree, const QString &untracked) {
                    QStringList arguments{QStringLiteral("commit-tree"), tree, QStringLiteral("-p"), entry.baseId,
                                          QStringLiteral("-p"), work->indexCommit};
                    if (!untracked.isEmpty())
                        arguments << QStringLiteral("-p") << untracked;
                    return arguments << QStringLiteral("-m") << message;
                };
                if (anythingTaken)
                    addCommitTreeSteps(op3, root, stashArguments(work->takenTree, work->takenUntracked), {}, &split->taken);
                if (anythingLeft)
                    addCommitTreeSteps(op3, root, stashArguments(work->restTree, work->restUntracked), entry.when, &split->rest);
            });
        });
    });
}

} // namespace gitease::core::SafetyPoints
