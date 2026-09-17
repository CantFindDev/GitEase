#include "ui/online/GitHubSession.h"

#include "app/settings/AppSettings.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QImage>
#include <QPainter>
#include <QPainterPath>

namespace gitease::ui {
namespace {

QString keychainService()
{
    return QString::fromLatin1(core::GitHub::kKeychainService);
}

QPixmap roundAvatar(const QImage &image)
{
    const int size = 64;
    QPixmap result(size, size);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath circle;
    circle.addEllipse(0, 0, size, size);
    painter.setClipPath(circle);
    painter.drawImage(QRect(0, 0, size, size), image);
    return result;
}

} // namespace

GitHubSession::GitHubSession(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http,
                             QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_http(http)
{
}

std::optional<QString> GitHubSession::token() const
{
    if (!isSignedIn())
        return std::nullopt;
    const std::optional<QByteArray> secret = m_platform.readSecret(keychainService(), m_user.login);
    return secret ? std::optional<QString>(QString::fromUtf8(*secret)) : std::nullopt;
}

void GitHubSession::restore()
{
    const QString login = m_settings.gitHubLogin();
    if (login.isEmpty())
        return;
    const std::optional<QByteArray> secret = m_platform.readSecret(keychainService(), login);
    if (!secret) {
        m_settings.setGitHubLogin({}); // the keychain entry was removed outside GitEase
        return;
    }
    core::GitHubUser user;
    user.login = login;
    setUser(user);

    core::GitHubApi(m_http, QString::fromUtf8(*secret)).fetchUser(this, [this, login](const core::GitHubUser &fresh,
                                                                                   const core::GitHubError &error) {
        if (m_user.login != login)
            return; // signed out or switched meanwhile
        if (error.kind == core::GitHubError::Kind::SignedOut) {
            signOut(); // the access was revoked on github.com
            return;
        }
        if (!error.isError() && fresh.login == login)
            setUser(fresh);
    });
}

void GitHubSession::completeSignIn(const QString &token, std::function<void(const QString &problem)> done)
{
    core::GitHubApi(m_http, token).fetchUser(this, [this, token, done](const core::GitHubUser &user,
                                                                       const core::GitHubError &error) {
        if (error.isError() || !user.isValid()) {
            done(error.kind == core::GitHubError::Kind::Offline
                     ? tr("GitEase couldn't reach GitHub. Check your internet connection and try again.")
                     : tr("GitHub didn't accept the sign-in. Please try again."));
            return;
        }
        if (!m_platform.storeSecret(keychainService(), user.login, token.toUtf8())) {
            done(tr("GitEase couldn't save the sign-in in your computer's password storage (keychain). "
                    "Make sure it is unlocked and try again."));
            return;
        }
        if (isSignedIn() && m_user.login != user.login)
            m_platform.deleteSecret(keychainService(), m_user.login);
        m_settings.setGitHubLogin(user.login);
        setUser(user);
        done({});
    });
}

void GitHubSession::signOut()
{
    if (!isSignedIn())
        return;
    m_platform.deleteSecret(keychainService(), m_user.login);
    m_settings.setGitHubLogin({});
    m_user = {};
    m_avatar = {};
    core::GitCredentials::setGitHubLogin({});
    emit changed();
}

void GitHubSession::setUser(const core::GitHubUser &user)
{
    const bool newAvatar = user.avatarUrl != m_user.avatarUrl;
    m_user = user;
    core::GitCredentials::setGitHubLogin(user.login);
    emit changed();
    if (newAvatar)
        loadAvatar();
}

void GitHubSession::loadAvatar()
{
    if (m_user.avatarUrl.isEmpty())
        return;
    core::HttpRequest request;
    request.url = QUrl(m_user.avatarUrl + QStringLiteral("&s=64"));
    const QString login = m_user.login;
    m_http.send(request, this, [this, login](const core::HttpResponse &response) {
        QImage image;
        if (m_user.login != login || !response.ok() || !image.loadFromData(response.body))
            return;
        m_avatar = roundAvatar(image);
        emit changed();
    });
}

} // namespace gitease::ui
