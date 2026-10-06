#include "core/process/GitCredentials.h"

#include "core/process/CredentialChannel.h"

#include <QRegularExpression>
#include <algorithm>
#include <QUrl>

namespace gitease::core {
namespace {

QString &askPassProgram()
{
    static QString program;
    return program;
}

const QString kGitHub = QStringLiteral("github.com");

/// The hosts looked after, github.com first.
QList<GitCredentials::Account> &known()
{
    static QList<GitCredentials::Account> accounts{{kGitHub, QString(), QString()}};
    return accounts;
}

bool anySignedIn()
{
    return std::any_of(known().cbegin(), known().cend(), [](const GitCredentials::Account &account) { return account.signedIn(); });
}

} // namespace

void GitCredentials::setAskPassProgram(const QString &program)
{
    askPassProgram() = program;
}

void GitCredentials::setAccount(const QString &host, const QString &login, const QString &gitUser)
{
    const QString name = host.toLower();
    for (Account &account : known()) {
        if (account.host == name) {
            account.login = login;
            account.gitUser = login.isEmpty() ? QString() : gitUser;
            return;
        }
    }
    known().append({name, login.isEmpty() ? QString() : gitUser, login});
}

void GitCredentials::removeHost(const QString &host)
{
    const QString name = host.toLower();
    if (name == kGitHub) {
        setAccount(kGitHub, {}, {});
        return;
    }
    known().removeIf([&name](const Account &account) { return account.host == name; });
}

QString GitCredentials::loginFor(const QString &host)
{
    const QString name = host.toLower();
    for (const Account &account : known()) {
        if (account.host == name)
            return account.login;
    }
    return {};
}

void GitCredentials::setGitHubLogin(const QString &login)
{
    setAccount(kGitHub, login, login);
}

QString GitCredentials::gitHubLogin()
{
    return loginFor(kGitHub);
}

QList<GitCredentials::Account> GitCredentials::accounts()
{
    return known();
}

QStringList GitCredentials::configArguments()
{
    QStringList arguments;
    for (const Account &account : known()) {
        const QString url = QStringLiteral("https://") + account.host;
        if (!account.signedIn()) {
            arguments << QStringLiteral("-c") << QStringLiteral("credential.%1.helper=").arg(url);
            continue;
        }
        if (askPassProgram().isEmpty())
            continue;
        // An empty helper resets the list of helpers for the host, so a stale saved password (or a
        // credential manager window) can't get in the way; git then asks GIT_ASKPASS.
        arguments << QStringLiteral("-c") << QStringLiteral("credential.%1.helper=").arg(url)
                  << QStringLiteral("-c") << QStringLiteral("credential.%1.username=%2").arg(url, account.gitUser);
    }
    return arguments;
}

bool GitCredentials::needsSignIn(const QString &remoteUrl)
{
    const QUrl url(remoteUrl.trimmed());
    if (url.scheme().compare(QLatin1StringView("https"), Qt::CaseInsensitive) != 0)
        return false;
    const QString host = url.host().toLower();
    return std::any_of(known().cbegin(), known().cend(),
                       [&host](const Account &account) { return account.host == host && !account.signedIn(); });
}

QMap<QString, QString> GitCredentials::environment()
{
    QMap<QString, QString> variables;
    const bool someSignedOut = std::any_of(known().cbegin(), known().cend(), [](const Account &account) { return !account.signedIn(); });
    if (someSignedOut) // nothing may ask in a terminal either: there is none
        variables.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    if (!anySignedIn() || askPassProgram().isEmpty())
        return variables;
    QList<Account> signedIn = known();
    signedIn.removeIf([](const Account &account) { return !account.signedIn(); });
    variables.insert(QStringLiteral("GIT_ASKPASS"), askPassProgram());
    variables.insert(QString::fromLatin1(kAskPassMarker), QStringLiteral("1"));
    variables.insert(QString::fromLatin1(kAccountsVariable), accountsValue(signedIn));
    // Where the running GitEase hands out the tokens, so the helper needn't open the keychain itself.
    const CredentialChannel &channel = CredentialChannel::instance();
    if (channel.isListening()) {
        variables.insert(QString::fromLatin1(CredentialChannel::kServerVariable), channel.serverName());
        variables.insert(QString::fromLatin1(CredentialChannel::kKeyVariable), QString::fromLatin1(channel.key()));
    }
    return variables;
}

QString GitCredentials::accountsValue(const QList<Account> &accounts)
{
    QStringList parts;
    for (const Account &account : accounts)
        parts.append(QStringList{account.host, account.gitUser, account.login}.join(QLatin1Char(',')));
    return parts.join(QLatin1Char(';'));
}

QList<GitCredentials::Account> GitCredentials::parseAccounts(const QString &value)
{
    QList<Account> accounts;
    for (const QString &part : value.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList fields = part.split(QLatin1Char(','));
        if (fields.size() == 3 && !fields.at(0).isEmpty() && !fields.at(1).isEmpty() && !fields.at(2).isEmpty())
            accounts.append({fields.at(0).toLower(), fields.at(1), fields.at(2)});
    }
    return accounts;
}

std::optional<QString> GitCredentials::answer(const QString &prompt, const QList<Account> &accounts,
                                              const std::function<std::optional<QString>(const Account &)> &readToken)
{
    // "Username for 'https://github.com': " or "Password for 'https://someone@github.com': " from git;
    // git-lfs asks the same with double quotes: "Username for \"https://github.com\"".
    static const QRegularExpression pattern(QStringLiteral(R"(^\s*(Username|Password) for (['"])([^'"]*)\2)"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(prompt);
    if (!match.hasMatch())
        return std::nullopt;
    const QUrl url(match.captured(3));
    if (url.scheme() != QLatin1StringView("https"))
        return std::nullopt;
    const QString host = url.host().toLower();
    const auto account = std::find_if(accounts.cbegin(), accounts.cend(), [&host](const Account &each) { return each.host == host; });
    if (account == accounts.cend() || !account->signedIn())
        return std::nullopt;
    if (match.captured(1).compare(QLatin1StringView("Username"), Qt::CaseInsensitive) == 0)
        return account->gitUser;
    if (!url.userName().isEmpty() && url.userName() != account->gitUser)
        return std::nullopt; // git asks for someone else's password
    return readToken(*account);
}

} // namespace gitease::core
