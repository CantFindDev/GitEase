#pragma once

#include "core/github/GitHub.h"

#include <QObject>
#include <QPixmap>

#include <functional>
#include <optional>

namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

// The GitHub account GitEase is signed in to. The login is remembered in the settings, the token in the
// OS keychain; while signed in, git gets the token through GitCredentials without any setup.
class GitHubSession final : public QObject {
    Q_OBJECT
public:
    GitHubSession(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http,
                  QObject *parent = nullptr);

    core::IHttpClient &http() const { return m_http; }
    bool isSignedIn() const { return !m_user.login.isEmpty(); }
    const core::GitHubUser &user() const { return m_user; }
    QPixmap avatar() const { return m_avatar; }
    std::optional<QString> token() const;

    // At startup: picks up an earlier sign-in and refreshes the account details in the background.
    void restore();
    // After the device flow: checks the token, stores it and signs in. `done` gets an empty string on
    // success, otherwise a plain explanation.
    void completeSignIn(const QString &token, std::function<void(const QString &problem)> done);
    void signOut();

signals:
    void changed();

private:
    void setUser(const core::GitHubUser &user);
    void loadAvatar();

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    core::IHttpClient &m_http;
    core::GitHubUser m_user;
    QPixmap m_avatar;
};

} // namespace gitease::ui
