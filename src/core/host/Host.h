#pragma once

#include "core/github/HttpClient.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

class QObject;

namespace gitease::core {

/// The kinds of hosting site GitEase can sign in to (docs/02 "Hosting platforms").
enum class HostKind { GitHub, GitLab };

/// What kind of profile a person made (docs/08): a GitEase Workspace has its own name, email and picture
/// and any number of connections; a GitHub or GitLab profile is exactly one account there and takes its
/// name, email and picture from it.
enum class ProfileKind { Workspace, GitHub, GitLab };

/// The servers a project's "Connect…" bar was told aren't a GitLab (by host, e.g. "git.example.com"),
/// kept per computer in the project's GitEase folder (`localFolder`), so it isn't offered again.
QStringList serversNotGitLab(const QString &localFolder);
/// Remembers that `hostId` isn't a GitLab for this project. False when it can't be written.
bool markNotGitLab(const QString &localFolder, const QString &hostId);

/// "workspace", "github" or "gitlab", as the settings keep it.
QString profileKindName(ProfileKind kind);
/// The kind kept as `name`; a Workspace for anything else (profiles made before kinds existed).
ProfileKind profileKindFromName(const QString &name);

/// The person's account on a host.
struct HostAccount {
    qint64 id = 0;
    QString login;
    QString name;
    QString email;        ///< public or primary email; may be empty
    QString avatarUrl;
    QString noReplyAddress; ///< the host's private address for this account, set by the host's API

    bool isValid() const { return !login.isEmpty(); }
    /// Works without sharing a real address: the host links snapshots to the account through it.
    QString noReplyEmail() const { return noReplyAddress; }
};

/// One project on a host.
struct HostRepository {
    QString name;
    QString fullName;  ///< owner/name (GitLab: the whole namespace path)
    QString description;
    QString cloneUrl;  ///< the https address git downloads from
    QString htmlUrl;
    bool isPrivate = false;
    QDateTime pushedAt;
};

/// What went wrong talking to a host's API.
struct HostError {
    enum class Kind {
        None,
        Offline,       ///< no answer from the host
        SignedOut,     ///< 401: the sign-in is no longer valid
        NoPermission,  ///< 403
        NotFound,      ///< 404
        NameTaken,     ///< creating a project whose name exists
        Other,
    };

    Kind kind = Kind::None;
    QString message;   ///< the host's own message, for details

    bool isError() const { return kind != Kind::None; }
};

/// A sign-in as a host hands it out. GitHub's never expires; GitLab's lasts two hours and is renewed
/// with `refresh`, which GitLab replaces at every renewal.
struct HostToken {
    QString access;
    QString refresh;
    QDateTime expiresAt; ///< invalid when it never expires

    bool isEmpty() const { return access.isEmpty(); }
    /// Whether it should be renewed before use at `now` (a few minutes early).
    bool needsRenewal(const QDateTime &now) const { return expiresAt.isValid() && now.secsTo(expiresAt) < 5 * 60; }
    /// How the keychain keeps it: the bare token when it never expires (as GitHub sign-ins always
    /// were), else a small JSON object.
    QByteArray serialize() const;
    static HostToken parse(const QByteArray &stored);

    bool operator==(const HostToken &) const = default;
};

/// The API calls GitEase needs from a host, with the token of one signed-in account.
class IHostApi {
public:
    virtual ~IHostApi() = default;

    virtual void fetchUser(QObject *context, std::function<void(const HostAccount &, const HostError &)> onResult) = 0;
    /// The account's projects (own and shared with it), most recently changed first.
    virtual void listRepositories(QObject *context,
                                  std::function<void(const QList<HostRepository> &, const HostError &)> onResult) = 0;
    virtual void createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                                  std::function<void(const HostRepository &, const HostError &)> onResult) = 0;
    /// Renames branch `from` of `fullName` to `to` on the host itself, which also works for the branch
    /// the project opens on (docs/14).
    virtual void renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                              std::function<void(const HostError &)> onResult) = 0;
};

/// One hosting site GitEase can sign in to: GitHub, gitlab.com, or a GitLab server of the person's own.
/// Everything that differs between them (sign-in addresses, API, how git is told who you are) is
/// answered here, so no dialog needs to know which one it is.
class Host {
public:
    Host() = default;
    static Host gitHub();
    /// A GitLab at `address` ("https://gitlab.com" or a server of its own). `clientId` is GitEase's
    /// application there; empty when the server has none (sign-in then takes an access token).
    static Host gitLab(const QUrl &address, const QString &clientId);
    /// GitEase's own application on gitlab.com.
    static QString gitLabComClientId();
    /// The host an https `remoteUrl` is on, for a project whose host the profile isn't connected to:
    /// GitHub or gitlab.com as they are, any other server taken to be a GitLab of its own (without an
    /// application id, so the person confirms it). Invalid for SSH and other addresses.
    static Host forRemote(const QString &remoteUrl);
    /// Whether `remoteUrl` is on a site GitEase knows by name (github.com, gitlab.com), so forRemote
    /// is certain rather than a guess.
    static bool isKnownSite(const QString &remoteUrl);

    bool isValid() const { return m_address.isValid(); }
    HostKind kind() const { return m_kind; }
    /// The site's address, "https://github.com".
    QUrl address() const { return m_address; }
    /// The host name that identifies it in settings and git's questions, "github.com".
    QString id() const { return m_address.host().toLower(); }
    /// What people call it: "GitHub", "GitLab", or a GitLab server's own host name.
    QString displayName() const;
    /// Whether signing in with a code shown on the site works (an application is registered there).
    bool hasDeviceSignIn() const { return !m_clientId.isEmpty(); }

    QString clientId() const { return m_clientId; }
    QString scopes() const;
    QUrl deviceCodeUrl() const;
    QUrl tokenUrl() const;
    /// Where the person types the code, when the host's answer doesn't say.
    QUrl verificationUrl() const;
    /// Where the person makes an access token by hand (servers without a GitEase application).
    QUrl accessTokenPage() const;
    /// The keychain entry's service name; the account name is the login.
    QString keychainService() const;

    /// The user name git sends with the token: GitHub takes the login, GitLab "oauth2".
    QString gitUserName(const QString &login) const;
    /// Whether `remoteUrl` is an https address on this host.
    bool owns(const QString &remoteUrl) const;
    /// "owner/name" (GitLab: the whole path) for an address on this host; empty otherwise.
    QString repositoryFromUrl(const QString &remoteUrl) const;
    /// Where a new account is made; empty for a GitLab server of the person's own.
    QUrl signUpUrl() const;
    /// The account's page on the site.
    QUrl profileUrl(const QString &login) const;

    /// The API, talking through `http` with `token`.
    std::unique_ptr<IHostApi> api(IHttpClient &http, const QString &token) const;

    /// Swaps `token`'s refresh part for a new sign-in (GitLab's last two hours). Answers with the new
    /// one, or an error (SignedOut when the host no longer accepts it).
    void renew(IHttpClient &http, const HostToken &token, QObject *context,
               std::function<void(const HostToken &, const HostError &)> onResult) const;
    /// The sign-in in a token endpoint's JSON answer (access_token, refresh_token, expires_in) at
    /// `now`; empty when there is none.
    static HostToken tokenFromAnswer(const QByteArray &json, const QDateTime &now);

    bool operator==(const Host &other) const { return m_kind == other.m_kind && id() == other.id(); }

    /// Whether a profile of `kind` may sign in to this host: a Workspace anywhere, a GitHub profile only
    /// on GitHub, a GitLab profile only on its one GitLab (`gitLabsHeld`, the ones it has; any while none).
    bool allowedFor(ProfileKind kind, const QStringList &gitLabsHeld) const;

private:
    HostKind m_kind = HostKind::GitHub;
    QUrl m_address;
    QString m_clientId;
};

} // namespace gitease::core
