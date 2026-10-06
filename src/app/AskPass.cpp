#include "app/AskPass.h"

#include "core/host/Host.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QCoreApplication>
#include <QString>
#include <QUrl>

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
    const QList<GitCredentials::Account> accounts = GitCredentials::parseAccounts(qEnvironmentVariable(GitCredentials::kAccountsVariable));
    const std::optional<QString> reply = GitCredentials::answer(prompt, accounts, [&](const GitCredentials::Account &account) -> std::optional<QString> {
        // The running GitEase holds the tokens (or is reading them); asking it keeps macOS from asking
        // about the keychain at every git command. The keychain is read here only for a git started
        // without GitEase around it.
        QCoreApplication helper(argc, argv);
        const QString channel = qEnvironmentVariable(core::CredentialChannel::kServerVariable);
        if (!channel.isEmpty()) // started by a running GitEase: only it is asked, never the keychain again
            return core::CredentialChannel::request(channel, qgetenv(core::CredentialChannel::kKeyVariable), account.host);
        const QUrl address(QStringLiteral("https://") + account.host);
        const core::Host host = account.host == QLatin1StringView("github.com") ? core::Host::gitHub() : core::Host::gitLab(address, {});
        std::optional<QByteArray> stored = platform->readSecret(host.keychainService(), account.login);
        // A server of its own may also be a plain Git server or a GitHub Enterprise Server.
        for (const core::Host &other : {core::Host::gitServer(address), core::Host::gitHubServer(address, {})}) {
            if (!stored && !host.isGitHubCom())
                stored = platform->readSecret(other.keychainService(), account.login);
        }
        if (!stored)
            return std::nullopt;
        const QString token = core::HostToken::parse(*stored).access;
        return token.isEmpty() ? std::nullopt : std::optional<QString>(token);
    });
    if (!reply)
        return 1; // git then reports a sign-in problem
    platform->writeStandardOutput(reply->toUtf8() + '\n');
    return 0;
}

} // namespace gitease::app
