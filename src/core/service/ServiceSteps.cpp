#include "core/service/ServiceSteps.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/model/Identity.h"
#include "core/service/GitOperation.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace gitease::core::ServiceSteps {

QString firstLine(const QByteArray &output)
{
    return QString::fromUtf8(output).section(QLatin1Char('\n'), 0, 0).trimmed();
}

GitCommand writeCommand(const QString &root, QStringList arguments)
{
    GitCommand command{std::move(arguments), root};
    command.readOnly = false;
    return command;
}

GitCommand pathspecCommand(const QString &root, QStringList arguments, const QStringList &paths)
{
    arguments << QStringLiteral("--pathspec-from-file=-") << QStringLiteral("--pathspec-file-nul");
    GitCommand command = writeCommand(root, std::move(arguments));
    command.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    for (const QString &path : paths) {
        command.standardInput += path.toUtf8();
        command.standardInput += '\0';
    }
    return command;
}

GitCommand literalPathCommand(const QString &root, QStringList arguments, const QString &path)
{
    arguments << QStringLiteral("--") << path;
    GitCommand command = writeCommand(root, std::move(arguments));
    command.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    return command;
}

GitCommand addOwnFilesCommand(const QString &root, const QStringList &paths, bool includeRemoved)
{
    QStringList arguments{QStringLiteral("add"), QStringLiteral("--force")};
    if (includeRemoved)
        arguments << QStringLiteral("--all");
    return pathspecCommand(root, std::move(arguments), paths);
}

bool anyConflicted(const QList<FileChange> &files)
{
    return std::any_of(files.cbegin(), files.cend(),
                       [](const FileChange &file) { return file.kind == ChangeKind::Conflicted; });
}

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
            self.failWith(problem(UserFacingError::Kind::IdentityMissing, QStringLiteral("guard_identityMissing"), {}));
        }
    });
}

namespace {

// Writes the message to a temporary file (stdin may be needed for paths) and runs `commit`.
void addCommitWithMessageFile(ScriptedGitOperation &operation, const QString &root, const QString &message,
                              const QStringList &paths, bool usePaths, const QMap<QString, QString> &environment = {})
{
    auto messageDir = std::make_shared<QTemporaryDir>();
    operation.addAction([messageDir, message, root, paths, usePaths, environment](ScriptedGitOperation &self) {
        const QString messagePath = messageDir->filePath(QStringLiteral("message.txt"));
        QFile messageFile(messagePath);
        if (!messageDir->isValid() || !messageFile.open(QIODevice::WriteOnly)
            || messageFile.write(message.toUtf8()) < 0) {
            self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_snapshotMessageNotWritten"), {}, messageFile.errorString()));
            return;
        }
        messageFile.close();
        const QStringList args{QStringLiteral("commit"), QStringLiteral("--quiet"), QStringLiteral("--file"), messagePath};
        GitCommand commit = usePaths ? pathspecCommand(root, args, paths) : writeCommand(root, args);
        commit.extraEnvironment.insert(environment);
        // Capturing messageDir keeps the message file alive until git has read it.
        self.addCommand(commit, [root, commit, messageDir, paths, usePaths, environment](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            if (result.exitCode != 1) {
                step.failWith(commit, result);
                return;
            }
            GitCommand staged{{QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                               QStringLiteral("--no-renames")},
                              root};
            staged.extraEnvironment.insert(environment);
            step.addCommand(staged, [commit, result, paths, usePaths](ScriptedGitOperation &probe, const GitResult &answer) {
                QStringList changed;
                for (const QByteArray &part : answer.standardOutput.split('\0')) {
                    if (!part.isEmpty())
                        changed.append(QString::fromUtf8(part));
                }
                const bool nothingNew = answer.succeeded()
                    && (usePaths ? std::none_of(paths.cbegin(), paths.cend(), [&changed](const QString &path) { return changed.contains(path); })
                                 : changed.isEmpty());
                if (nothingNew)
                    probe.failWith(blocked(QStringLiteral("guard_nothingNewToSave")));
                else
                    probe.failWith(commit, result);
            });
        });
    });
}

} // namespace

void addCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                    const QStringList &paths)
{
    addCommitWithMessageFile(operation, root, message, paths, true);
}

void addCommitAllSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                       const QMap<QString, QString> &environment)
{
    addCommitWithMessageFile(operation, root, message, {}, false, environment);
}

void addSetConfigSteps(ScriptedGitOperation &operation, const QString &root, const QString &key, const QString &value)
{
    operation.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"),
                                             QStringLiteral("gitease.") + key, value}));
}

void addUnsetConfigSteps(ScriptedGitOperation &operation, const QString &root, const QString &key)
{
    // Exit code 5 means "wasn't set", which is fine.
    operation.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"),
                                             QStringLiteral("--unset-all"), QStringLiteral("gitease.") + key}),
                         [](ScriptedGitOperation &, const GitResult &) {});
}

} // namespace gitease::core::ServiceSteps
