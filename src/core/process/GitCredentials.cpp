#include "core/process/GitCredentials.h"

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
    if (signedInLogin().isEmpty() || askPassProgram().isEmpty())
        return {};
    // An empty helper resets the list of helpers for github.com, so a stale saved password (or a
    // credential manager window) can't get in the way; git then asks GIT_ASKPASS.
    return {QStringLiteral("-c"), QStringLiteral("credential.%1.helper=").arg(kGitHubUrl),
            QStringLiteral("-c"), QStringLiteral("credential.%1.username=%2").arg(kGitHubUrl, signedInLogin())};
}

QMap<QString, QString> GitCredentials::environment()
{
    if (signedInLogin().isEmpty() || askPassProgram().isEmpty())
        return {};
    return {{QStringLiteral("GIT_ASKPASS"), askPassProgram()},
            {QString::fromLatin1(kAskPassMarker), QStringLiteral("1")},
            {QString::fromLatin1(kLoginVariable), signedInLogin()}};
}

std::optional<QString> GitCredentials::answer(const QString &prompt, const QString &login,
                                              const std::function<std::optional<QString>()> &readToken)
{
    // "Username for 'https://github.com': " or "Password for 'https://someone@github.com': "
    static const QRegularExpression pattern(QStringLiteral(R"(^\s*(Username|Password) for '([^']*)')"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(prompt);
    if (!match.hasMatch() || login.isEmpty())
        return std::nullopt;
    const QUrl url(match.captured(2));
    if (url.scheme() != QLatin1StringView("https") || url.host().compare(QLatin1StringView("github.com"), Qt::CaseInsensitive) != 0)
        return std::nullopt;
    if (match.captured(1).compare(QLatin1StringView("Username"), Qt::CaseInsensitive) == 0)
        return login;
    if (!url.userName().isEmpty() && url.userName() != login)
        return std::nullopt; // git asks for someone else's password
    return readToken();
}

} // namespace gitease::core
