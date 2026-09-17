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

struct BackupState {
    QString headCommit;
    QString tree;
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

} // namespace

QString makeRefName(const QString &action, const QDateTime &when)
{
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9-]+"));
    QString safeAction = action.toLower();
    safeAction.replace(unsafe, QStringLiteral("-"));
    return kRefPrefix + when.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('-')
           + QString::number(QRandomGenerator::global()->bounded(0x10000), 16) + QLatin1Char('-') + safeAction;
}

void addCreateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &action,
                    std::shared_ptr<QString> createdRef)
{
    auto state = std::make_shared<BackupState>();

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
    operation.addCommand(indexLocation, [state, repositoryRoot, indexLocation](ScriptedGitOperation &op,
                                                                               const GitResult &result) {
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

        // 3. Record the whole working folder into the temporary index.
        const GitCommand addAll = command(repositoryRoot, {QStringLiteral("add"), QStringLiteral("--all")},
                                          state->indexPath);
        op.addCommand(addAll);

        // 4. Turn it into a tree.
        const GitCommand writeTree = command(repositoryRoot, {QStringLiteral("write-tree")}, state->indexPath);
        op.addCommand(writeTree, [state, writeTree](ScriptedGitOperation &op2, const GitResult &treeResult) {
            if (!treeResult.succeeded()) {
                op2.failWith(writeTree, treeResult);
                return;
            }
            state->tree = firstLine(treeResult.standardOutput);
        });

        // 5. Wrap the tree in a commit. GitEase is the author, so this works before the user set a name.
        op.addAction([state, repositoryRoot](ScriptedGitOperation &op2) {
            QStringList args{QStringLiteral("commit-tree"), state->tree};
            if (!state->headCommit.isEmpty())
                args << QStringLiteral("-p") << state->headCommit;
            args << QStringLiteral("-m") << QStringLiteral("GitEase safety backup");
            GitCommand commitTree = command(repositoryRoot, args);
            for (const char *prefix : {"GIT_AUTHOR", "GIT_COMMITTER"}) {
                commitTree.extraEnvironment.insert(QLatin1StringView(prefix) + QStringLiteral("_NAME"),
                                                   QStringLiteral("GitEase"));
                commitTree.extraEnvironment.insert(QLatin1StringView(prefix) + QStringLiteral("_EMAIL"),
                                                   QStringLiteral("gitease@localhost"));
            }
            op2.addCommand(commitTree, [state, commitTree](ScriptedGitOperation &op3, const GitResult &commitResult) {
                if (!commitResult.succeeded()) {
                    op3.failWith(commitTree, commitResult);
                    return;
                }
                state->commit = firstLine(commitResult.standardOutput);
            });
        });
    });

    // 6. Point a new, never-before-used ref at it (the empty old value makes git refuse to overwrite).
    operation.addAction([state, repositoryRoot, action, createdRef](ScriptedGitOperation &op) {
        const QString ref = makeRefName(action, QDateTime::currentDateTime());
        const GitCommand updateRef = command(repositoryRoot, {QStringLiteral("update-ref"), QStringLiteral("-m"),
                                                              QStringLiteral("GitEase safety backup"), ref,
                                                              state->commit, QString()});
        op.addCommand(updateRef, [state, ref, createdRef, updateRef](ScriptedGitOperation &op2,
                                                                      const GitResult &result) {
            state->tempDir.reset();
            if (!result.succeeded()) {
                op2.failWith(updateRef, result);
                return;
            }
            if (createdRef)
                *createdRef = ref;
        });
    });
}

} // namespace gitease::core::SafetyPoints
