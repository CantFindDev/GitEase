#pragma once

#include "core/github/HttpClient.h"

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

struct GitHubUser {
    qint64 id = 0;
    QString login;
    QString name;
    QString email;     // public or primary email; may be empty
    QString avatarUrl;

    bool isValid() const { return !login.isEmpty(); }
    // Works without sharing a real address: GitHub links snapshots to the account through it.
    QString noReplyEmail() const { return QStringLiteral("%1+%2@users.noreply.github.com").arg(id).arg(login); }
};

struct GitHubRepository {
    QString name;
    QString fullName;  // owner/name
    QString description;
    QString cloneUrl;  // https://github.com/owner/name.git
    QString htmlUrl;
    bool isPrivate = false;
    QDateTime pushedAt;
};

struct GitHubError {
    enum class Kind {
        None,
        Offline,       // no answer from GitHub
        SignedOut,     // 401: the token is no longer valid
        NoPermission,  // 403
        NotFound,      // 404
        NameTaken,     // 422 when creating a repository whose name exists
        Other,
    };

    Kind kind = Kind::None;
    QString message;   // GitHub's own message, for details

    bool isError() const { return kind != Kind::None; }
};

// The few GitHub REST API calls GitEase needs. Parsing is separate and pure so it can be tested.
class GitHubApi {
public:
    GitHubApi(IHttpClient &http, QString token);

    void fetchUser(QObject *context, std::function<void(const GitHubUser &, const GitHubError &)> onResult);
    // The user's repositories (own, collaborator and organization member), most recently pushed first.
    void listRepositories(QObject *context,
                          std::function<void(const QList<GitHubRepository> &, const GitHubError &)> onResult);
    void createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                          std::function<void(const GitHubRepository &, const GitHubError &)> onResult);
    /// Renames branch `from` of `fullName` (owner/name) to `to` on GitHub itself, which also works
    /// for the branch the repository opens on (docs/14).
    void renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                      std::function<void(const GitHubError &)> onResult);

    /// "owner/name" for a github.com address (https or ssh, with or without .git); empty otherwise.
    static QString repositoryFromUrl(const QString &url);

    static GitHubError errorFrom(const HttpResponse &response);
    static GitHubUser parseUser(const QByteArray &json);
    static QString parsePrimaryEmail(const QByteArray &json);
    static GitHubRepository parseRepository(const QByteArray &json);
    static QList<GitHubRepository> parseRepositories(const QByteArray &json);

private:
    HttpRequest request(const QByteArray &method, const QString &path, const QByteArray &body = {}) const;

    IHttpClient &m_http;
    QString m_token;
};

} // namespace gitease::core
