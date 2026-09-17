#include "app/AskPass.h"

#include "core/github/GitHub.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QString>

namespace gitease::app {

std::optional<int> runAskPassIfRequested(int argc, char *argv[])
{
    using core::GitCredentials;
    if (!qEnvironmentVariableIsSet(GitCredentials::kAskPassMarker) || argc < 2)
        return std::nullopt;
    const QString prompt = QString::fromLocal8Bit(argv[1]);
    if (!prompt.contains(QLatin1StringView(" for '")))
        return std::nullopt; // not a credential question: start normally

    const std::unique_ptr<platform::IPlatform> platform = platform::createPlatform();
    const QString login = qEnvironmentVariable(GitCredentials::kLoginVariable);
    const std::optional<QString> reply = GitCredentials::answer(prompt, login, [&]() -> std::optional<QString> {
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
