#include "core/safety/SafetyPoints.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/service/GitOperation.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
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
    return {QStringLiteral("for-each-ref"), QStringLiteral("--sort=-creatordate"),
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

void addCreateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                    const QString &versionName, std::shared_ptr<QString> createdRef)
{
    auto state = std::make_shared<BackupState>();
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
            op.failWith(UserFacingError{UserFacingError::Kind::Unknown,
                                        QCoreApplication::translate("SafetyPoints", "Couldn't create a safety backup"),
                                        QCoreApplication::translate("SafetyPoints", "GitEase couldn't create a temporary folder."),
                                        QCoreApplication::translate("SafetyPoints", "Check that your disk isn't full, then try again."),
                                        state->tempDir->errorString()});
            return;
        }
        state->indexPath = state->tempDir->filePath(QStringLiteral("index"));
        const QString realIndex = QDir(repositoryRoot).absoluteFilePath(firstLine(result.standardOutput));
        if (QFile::exists(realIndex))
            QFile::copy(realIndex, state->indexPath); // best effort: without it git simply hashes more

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
                    *commit = firstLine(commitResult.standardOutput);
            });
        });
    });

    addStoreRefSteps(operation, repositoryRoot, makeRefName(reason, QDateTime::currentDateTime()), commit, createdRef);
}

void addPutAsideSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                      const QString &versionName, std::shared_ptr<QString> createdRef)
{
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

} // namespace gitease::core::SafetyPoints
