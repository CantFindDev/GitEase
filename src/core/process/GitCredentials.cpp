#include "core/process/GitCredentials.h"

#include "core/process/CredentialChannel.h"

#include <QRegularExpression>
#include <QUrl>

namespace gitease::core {
namespace {

QString &askPassProgram()
{
    static QString program;
    return program;
}

QString &signedInLogin()
{
    static QString login;
    return login;
}

const QString kGitHubUrl = QStringLiteral("https://github.com");

} // namespace

void GitCredentials::setAskPassProgram(const QString &program)
{
    askPassProgram() = program;
}

void GitCredentials::setGitHubLogin(const QString &login)
{
    signedInLogin() = login;
}

QString GitCredentials::gitHubLogin()
{
    return signedInLogin();
}

QStringList GitCredentials::configArguments()
{
    if (signedInLogin().isEmpty())
        return {QStringLiteral("-c"), QStringLiteral("credential.%1.helper=").arg(kGitHubUrl)};
    if (askPassProgram().isEmpty())
        return {};
    // An empty helper resets the list of helpers for github.com, so a stale saved password (or a
    // credential manager window) can't get in the way; git then asks GIT_ASKPASS.
    return {QStringLiteral("-c"), QStringLiteral("credential.%1.helper=").arg(kGitHubUrl),
            QStringLiteral("-c"), QStringLiteral("credential.%1.username=%2").arg(kGitHubUrl, signedInLogin())};
}

bool GitCredentials::needsSignIn(const QString &remoteUrl)
{
    const QUrl url(remoteUrl.trimmed());
    return signedInLogin().isEmpty() && url.scheme().compare(QLatin1StringView("https"), Qt::CaseInsensitive) == 0
        && url.host().compare(QLatin1StringView("github.com"), Qt::CaseInsensitive) == 0;
}

QMap<QString, QString> GitCredentials::environment()
{
    if (signedInLogin().isEmpty()) // nothing may ask in a terminal either: there is none
        return {{QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0")}};
    if (askPassProgram().isEmpty())
        return {};
    QMap<QString, QString> variables{{QStringLiteral("GIT_ASKPASS"), askPassProgram()},
                                     {QString::fromLatin1(kAskPassMarker), QStringLiteral("1")},
                                     {QString::fromLatin1(kLoginVariable), signedInLogin()}};
    // Where the running GitEase hands out the token, so the helper needn't open the keychain itself.
    const CredentialChannel &channel = CredentialChannel::instance();
    if (channel.isListening()) {
        variables.insert(QString::fromLatin1(CredentialChannel::kServerVariable), channel.serverName());
        variables.insert(QString::fromLatin1(CredentialChannel::kKeyVariable), QString::fromLatin1(channel.key()));
    }
    return variables;
}

std::optional<QString> GitCredentials::answer(const QString &prompt, const QString &login,
                                              const std::function<std::optional<QString>()> &readToken)
{
    // "Username for 'https://github.com': " or "Password for 'https://someone@github.com': " from git;
    // git-lfs asks the same with double quotes: "Username for \"https://github.com\"".
    static const QRegularExpression pattern(QStringLiteral(R"(^\s*(Username|Password) for (['"])([^'"]*)\2)"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(prompt);
    if (!match.hasMatch() || login.isEmpty())
        return std::nullopt;
    const QUrl url(match.captured(3));
    if (url.scheme() != QLatin1StringView("https") || url.host().compare(QLatin1StringView("github.com"), Qt::CaseInsensitive) != 0)
        return std::nullopt;
    if (match.captured(1).compare(QLatin1StringView("Username"), Qt::CaseInsensitive) == 0)
        return login;
    if (!url.userName().isEmpty() && url.userName() != login)
        return std::nullopt; // git asks for someone else's password
    return readToken();
}

} // namespace gitease::core
