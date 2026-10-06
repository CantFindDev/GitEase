#pragma once

#include "core/host/Host.h"

#include <QHash>
#include <QObject>
#include <QPixmap>

#include <functional>
#include <optional>

class QTimer;

namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

// The account GitEase is signed in to on one host (GitHub, gitlab.com, a GitLab of the person's own).
// The login is remembered in the settings, the token in the OS keychain; while signed in, git gets the
// token through GitCredentials without any setup. A GitLab sign-in lasts two hours: it is renewed
// quietly a few minutes before it ends, and the keychain keeps the newest one.
class HostSession final : public QObject {
    Q_OBJECT
public:
    HostSession(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http,
                core::Host host, QObject *parent = nullptr);

    core::IHttpClient &http() const { return m_http; }
    const core::Host &host() const { return m_host; }
    /// Where the profile's settings keep this connection: "github", or "gitlab/<host>".
    QString settingsPrefix() const;
    bool isSignedIn() const { return !m_user.login.isEmpty(); }
    const core::HostAccount &user() const { return m_user; }
    QPixmap avatar() const { return m_avatar; }
    std::optional<QString> token() const;
    /// The host's API with this account's token; empty while signed out or the token can't be read.
    std::unique_ptr<core::IHostApi> api() const;

    // At startup: picks up an earlier sign-in and refreshes the account details in the background.
    void restore();
    // After the device flow (or a pasted access token): checks the token, stores it and signs in.
    // `done` gets an empty string on success, otherwise a plain explanation.
    void completeSignIn(const core::HostToken &token, std::function<void(const QString &problem)> done);
    /// Signs out: the token leaves the keychain (unless another profile uses the same account) and
    /// the account is remembered as signed out, offered again by "Sign in again".
    void signOut();
    /// Checks `token` and keeps it in the keychain for an account of a profile that isn't the active
    /// one; nothing about this session changes. `done` gets the account, or a plain explanation.
    void connectForOtherProfile(const core::HostToken &token,
                                std::function<void(const core::HostAccount &user, const QString &problem)> done);
    /// Takes `login`'s token out of the keychain (a profile that isn't active signed out of it).
    void forgetToken(const QString &login);
    /// Signs out and forgets the account altogether (the profile's "Remove" on the connection).
    void removeAccount();
    /// The account this profile signed out of, or empty.
    QString signedOutLogin() const;

    /// Reads the account's name, email and picture again when only the login is known (the read at
    /// start failed); asks the keychain once more if it has to.
    void ensureDetails();
    /// Another profile became active: drops this account (without signing it out) and picks up
    /// that profile's, reusing a token already read this launch.
    void reload();
    /// Answers whether a profile other than the active one is signed in as `login`, so signing out
    /// here leaves that profile's keychain entry alone.
    void setLoginInUseElsewhere(std::function<bool(const QString &login)> inUse) { m_inUseElsewhere = std::move(inUse); }

signals:
    void changed();

private:
    /// Which account `token` belongs to: the host's answer, or the user name typed with it on a plain
    /// Git server.
    void whoIsIt(const core::HostToken &token, std::function<void(const core::HostAccount &, const core::HostError &)> answer);
    /// Keeps `token` in memory, gives it to git's password helper (CredentialChannel) and plans its
    /// renewal; an empty one forgets it.
    void holdToken(const core::HostToken &token);
    void setUser(const core::HostAccount &user);
    /// Fetches the account's details with the held token; a revoked token signs out.
    void refreshUser(const QString &login);
    /// Swaps the held sign-in for a new one before it ends (GitLab); a refused renewal signs out.
    void renew();
    void loadAvatar();
    /// "GitHub: …" in the log, with this host's name.
    QString logPrefix() const;

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    core::IHttpClient &m_http;
    core::Host m_host;
    core::HostAccount m_user;
    QPixmap m_avatar;
    QTimer *m_renewal;
    bool m_readingToken = false; ///< the background keychain read at start hasn't answered yet
    mutable core::HostToken m_token; ///< read from the keychain once a launch (or kept at sign-in), so macOS asks once
    mutable QHash<QString, core::HostToken> m_tokens; ///< every account's token read this launch, so switching back asks no one
    std::function<bool(const QString &)> m_inUseElsewhere;
};

} // namespace gitease::ui
