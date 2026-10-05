#include "app/AskPass.h"

#include "core/github/GitHub.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QCoreApplication>
#include <QString>

namespace gitease::app {

std::optional<int> runAskPassIfRequested(int argc, char *argv[])
{
    using core::GitCredentials;
    if (!qEnvironmentVariableIsSet(GitCredentials::kAskPassMarker) || argc < 2)
        return std::nullopt;
    // Run by git as its password helper: answer or refuse, but never open the app. A question this
    // doesn't recognise is refused, rather than starting a whole GitEase that nobody asked for.
    const QString prompt = QString::fromLocal8Bit(argv[1]);

    const std::unique_ptr<platform::IPlatform> platform = platform::createPlatform();
    const QString login = qEnvironmentVariable(GitCredentials::kLoginVariable);
    const std::optional<QString> reply = GitCredentials::answer(prompt, login, [&]() -> std::optional<QString> {
        // The running GitEase holds the token (or is reading it); asking it keeps macOS from asking
        // about the keychain at every git command. The keychain is read here only for a git started
        // without GitEase around it.
        QCoreApplication helper(argc, argv);
        const QString channel = qEnvironmentVariable(core::CredentialChannel::kServerVariable);
        if (!channel.isEmpty()) // started by a running GitEase: only it is asked, never the keychain again
            return core::CredentialChannel::request(channel, qgetenv(core::CredentialChannel::kKeyVariable));
        const std::optional<QByteArray> token =
            platform->readSecret(QString::fromLatin1(core::GitHub::kKeychainService), login);
        return token ? std::optional<QString>(QString::fromUtf8(*token)) : std::nullopt;
    });
    if (!reply)
        return 1; // git then reports a sign-in problem
    platform->writeStandardOutput(reply->toUtf8() + '\n');
    return 0;
}

} // namespace gitease::app
