#pragma once

#include "core/github/HttpClient.h"
#include "core/host/Host.h"

#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>

namespace gitease::core {

namespace GitHub {

// GitEase's OAuth App (device flow enabled). Public by design: device flow needs no client secret.
inline constexpr const char *kClientId = "Ov23li8UvhLBFTBg8CFL";
inline constexpr const char *kScopes = "repo read:user user:email";
// Where the token is kept in the OS keychain (the account name is the GitHub login).
inline constexpr const char *kKeychainService = "GitEase GitHub";
inline constexpr const char *kSignUpUrl = "https://github.com/signup";

} // namespace GitHub

// The few GitHub REST API calls GitEase needs. Parsing is separate and pure so it can be tested.
class GitHubApi final : public IHostApi {
public:
    /// `apiBase` is github.com's API, or a GitHub Enterprise Server's ("https://host/api/v3").
    GitHubApi(IHttpClient &http, QString token, QString apiBase = QStringLiteral("https://api.github.com"));

    void fetchUser(QObject *context, std::function<void(const HostAccount &, const HostError &)> onResult) override;
    // The user's repositories (own, collaborator and organization member), most recently pushed first.
    void listRepositories(QObject *context,
                          std::function<void(const QList<HostRepository> &, const HostError &)> onResult) override;
    void createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                          std::function<void(const HostRepository &, const HostError &)> onResult) override;
    void renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                      std::function<void(const HostError &)> onResult) override;

    /// "owner/name" for a github.com address (https or ssh, with or without .git); empty otherwise.
    static QString repositoryFromUrl(const QString &url);

    static HostError errorFrom(const HttpResponse &response);
    static HostAccount parseUser(const QByteArray &json);
    static QString parsePrimaryEmail(const QByteArray &json);
    static HostRepository parseRepository(const QByteArray &json);
    static QList<HostRepository> parseRepositories(const QByteArray &json);

private:
    HttpRequest request(const QByteArray &method, const QString &path, const QByteArray &body = {}) const;

    IHttpClient &m_http;
    QString m_token;
    QString m_base;
};

} // namespace gitease::core
