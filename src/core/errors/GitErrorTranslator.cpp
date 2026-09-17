#include "core/errors/GitErrorTranslator.h"

#include <QCoreApplication>

#include <initializer_list>

namespace gitease::core {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("GitErrorTranslator", text);
}

bool containsAny(const QString &haystack, std::initializer_list<const char *> needles)
{
    for (const char *needle : needles) {
        if (haystack.contains(QLatin1StringView(needle), Qt::CaseInsensitive))
            return true;
    }
    return false;
}

UserFacingError make(UserFacingError::Kind kind, QString title, QString message, QString suggestion)
{
    return {kind, std::move(title), std::move(message), std::move(suggestion), {}};
}

UserFacingError classify(const GitResult &result)
{
    using Kind = UserFacingError::Kind;
    const QString &err = result.standardError;

    if (!result.started || result.crashed) {
        return make(Kind::GitNotRunnable, tr("GitEase couldn't run Git"),
                    tr("Git didn't start or stopped unexpectedly."),
                    tr("Try again. If this keeps happening, reinstall Git and restart GitEase."));
    }
    if (containsAny(err, {"dubious ownership", "safe.directory"})) {
        return make(Kind::UntrustedFolder, tr("Git doesn't trust this folder yet"),
                    tr("This folder belongs to a different user account on this computer, so Git "
                       "refuses to work in it for safety."),
                    tr("Open a folder that belongs to your own account, or ask the owner of the "
                       "computer for help."));
    }
    if (containsAny(err, {"author identity unknown", "please tell me who you are",
                          "empty ident name", "unable to auto-detect email address"})) {
        return make(Kind::IdentityMissing, tr("Tell GitEase who you are"),
                    tr("Each snapshot records who made it, but your name and email aren't set yet."),
                    tr("Enter your name and email, then save the snapshot again."));
    }
    if (containsAny(err, {"not a git repository"})) {
        return make(Kind::NotARepository, tr("This folder isn't tracked yet"),
                    tr("GitEase isn't keeping snapshots of this folder."),
                    tr("Choose a different folder, or start tracking this one."));
    }
    if (containsAny(err, {"filename too long", "path too long"})) {
        return make(Kind::PathTooLong, tr("A file path is too long"),
                    tr("Some files are inside very deeply nested folders, and Windows can't "
                       "handle paths that long by default."),
                    tr("Move the project to a shorter folder path (for example closer to your "
                       "drive's root), or turn on long path support when GitEase offers it."));
    }
    if (containsAny(err, {"index.lock", "another git process seems to be running"})) {
        return make(Kind::RepositoryBusy, tr("Another program is working on this project"),
                    tr("A different Git program is using this project right now."),
                    tr("Wait a moment and try again. If it keeps happening, close other Git tools "
                       "and restart your computer."));
    }
    // Sign-in comes before file-in-use: SSH reports "Permission denied (publickey)".
    if (containsAny(err, {"authentication failed", "could not read username",
                          "terminal prompts disabled", "permission denied (publickey",
                          "returned error: 403", "access denied"})) {
        return make(Kind::SignInFailed, tr("Sign-in didn't work"),
                    tr("The server didn't accept your sign-in for this project."),
                    tr("Check that you have access to this project and sign in again."));
    }
    if (containsAny(err, {"used by another process", "device or resource busy", "unable to unlink",
                          "permission denied", "invalid argument"})) {
        return make(Kind::FileInUse, tr("A file is in use"),
                    tr("Another program has a file from this project open, so it can't be changed."),
                    tr("Close the program using this file and try again."));
    }
    if (containsAny(err, {"could not resolve host", "failed to connect", "connection timed out",
                          "network is unreachable", "could not read from remote repository"})) {
        return make(Kind::NetworkUnavailable, tr("Can't reach the server"),
                    tr("GitEase couldn't connect to the place where this project is shared."),
                    tr("Check your internet connection and try again."));
    }
    return make(Kind::Unknown, tr("Something went wrong"),
                tr("Git reported a problem GitEase doesn't recognize yet."),
                tr("Try again. If it keeps happening, copy the details below and ask for help."));
}

} // namespace

UserFacingError GitErrorTranslator::translate(const GitCommand &command, const GitResult &result)
{
    UserFacingError error = classify(result);
    error.details = formatDetails(command, result);
    return error;
}

UserFacingError GitErrorTranslator::unexpectedOutput(const GitCommand &command, const GitResult &result)
{
    UserFacingError error = make(UserFacingError::Kind::UnexpectedOutput,
                                 tr("GitEase didn't understand Git's answer"),
                                 tr("Git worked, but replied in a way GitEase doesn't expect. Your "
                                    "files were not changed."),
                                 tr("Make sure Git is up to date, then try again."));
    error.details = formatDetails(command, result);
    return error;
}

QString GitErrorTranslator::formatDetails(const GitCommand &command, const GitResult &result)
{
    QString details = QStringLiteral("$ git %1\n").arg(command.arguments.join(QLatin1Char(' ')));
    if (!command.workingDirectory.isEmpty())
        details += QStringLiteral("in: %1\n").arg(command.workingDirectory);
    if (!result.started)
        details += QStringLiteral("could not start: %1\n").arg(result.launchError);
    else if (result.crashed)
        details += QStringLiteral("git crashed\n");
    else
        details += QStringLiteral("exit code: %1\n").arg(result.exitCode);
    if (!result.standardError.isEmpty())
        details += QLatin1Char('\n') + result.standardError.trimmed() + QLatin1Char('\n');
    return details;
}

} // namespace gitease::core
