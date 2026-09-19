#include "core/service/ServiceSteps.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/model/Identity.h"
#include "core/service/GitOperation.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace gitease::core::ServiceSteps {

QString text(const char *source)
{
    return QCoreApplication::translate("GitService", source);
}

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

UserFacingError notAllowed(const QString &title, const QString &message, const QString &suggestion)
{
    UserFacingError error;
    error.kind = UserFacingError::Kind::NotAllowed;
    error.severity = UserFacingError::Severity::Blocking; // a guard rail, not a breakage
    error.literalTitle = title;
    error.literalMessage = message;
    error.literalSuggestion = suggestion;
    return error;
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
            self.failWith(literalError(UserFacingError::Kind::IdentityMissing, text("Tell GitEase who you are"),
                                          text("Each snapshot records who made it, but your name and email aren't set yet."),
                                          text("Enter your name and email, then save the snapshot again."), {}));
        }
    });
}

namespace {

// Writes the message to a temporary file (stdin may be needed for paths) and runs `commit`.
void addCommitWithMessageFile(ScriptedGitOperation &operation, const QString &root, const QString &message,
                              const QStringList &paths, bool usePaths)
{
    auto messageDir = std::make_shared<QTemporaryDir>();
    operation.addAction([messageDir, message, root, paths, usePaths](ScriptedGitOperation &self) {
        const QString messagePath = messageDir->filePath(QStringLiteral("message.txt"));
        QFile messageFile(messagePath);
        if (!messageDir->isValid() || !messageFile.open(QIODevice::WriteOnly)
            || messageFile.write(message.toUtf8()) < 0) {
            self.failWith(literalError(UserFacingError::Kind::Unknown, text("Couldn't save the snapshot"),
                                          text("GitEase couldn't write a temporary file."),
                                          text("Check that your disk isn't full, then try again."),
                                          messageFile.errorString()));
            return;
        }
        messageFile.close();
        const QStringList args{QStringLiteral("commit"), QStringLiteral("--quiet"), QStringLiteral("--file"), messagePath};
        const GitCommand commit = usePaths ? pathspecCommand(root, args, paths) : writeCommand(root, args);
        // Capturing messageDir keeps the message file alive until git has read it.
        self.addCommand(commit, [commit, messageDir](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            const QString output = QString::fromUtf8(result.standardOutput) + result.standardError;
            if (result.exitCode == 1 && (output.contains(QLatin1StringView("nothing to commit"))
                                         || output.contains(QLatin1StringView("no changes added to commit")))) {
                step.failWith(notAllowed(text("Nothing new to save"), text("These files are already exactly like that.")));
                return;
            }
            step.failWith(commit, result);
        });
    });
}

} // namespace

void addCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                    const QStringList &paths)
{
    addCommitWithMessageFile(operation, root, message, paths, true);
}

void addCommitAllSteps(ScriptedGitOperation &operation, const QString &root, const QString &message)
{
    addCommitWithMessageFile(operation, root, message, {}, false);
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
