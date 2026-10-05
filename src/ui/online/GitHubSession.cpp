#include "ui/online/GitHubSession.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"

#include "app/settings/AppSettings.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QFutureWatcher>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QtConcurrent>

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
    if (m_token.isEmpty()) {
        // Still being read at start: wait for that answer rather than asking the keychain twice.
        if (m_readingToken)
            return std::nullopt;
        // The keychain said no at start: ask once more now that something the person did needs it.
        const std::optional<QByteArray> secret = m_platform.readSecret(keychainService(), m_user.login);
        if (!secret)
            return std::nullopt;
        m_token = QString::fromUtf8(*secret);
        m_tokens.insert(m_user.login, m_token);
        core::CredentialChannel::instance().setToken(m_token);
    }
    return m_token;
}

void GitHubSession::restore()
{
    const QString login = m_settings.gitHubLogin();
    if (login.isEmpty())
        return;
    // Signed in from the first moment: the sign-in stays until the person signs out or GitHub takes
    // the access back. The token comes from the keychain in the background, because macOS may stop to
    // ask about the keychain first, and the window must not wait for that answer.
    core::GitHubUser user;
    user.login = login;
    setUser(user);
    if (const QString known = m_tokens.value(login); !known.isEmpty()) {
        holdToken(known); // read earlier this launch, for this or another profile
        refreshUser(login);
        return;
    }
    const platform::IPlatform *platform = &m_platform;
    const QString service = keychainService();
    m_readingToken = true;
    core::CredentialChannel::instance().setWaiting(); // git's helpers wait for this one read
    auto *reading = new QFutureWatcher<std::optional<QByteArray>>(this);
    connect(reading, &QFutureWatcher<std::optional<QByteArray>>::finished, this, [this, reading, login] {
        const std::optional<QByteArray> secret = reading->result();
        reading->deleteLater();
        m_readingToken = false;
        if (m_user.login != login)
            return; // signed out or switched meanwhile
        if (!secret) {
            qCWarning(core::logNet) << "GitHub: the keychain gave no sign-in for this account (denied or missing)";
            // Denied or not reachable now: still signed in. Waiting helpers get no answer, so
            // background work fails quietly; something the person starts asks the keychain again.
            core::CredentialChannel::instance().setToken({});
            return;
        }
        holdToken(QString::fromUtf8(*secret));
        refreshUser(login);
        emit changed();
    });
    reading->setFuture(QtConcurrent::run([platform, service, login] { return platform->readSecret(service, login); }));
}

void GitHubSession::refreshUser(const QString &login)
{
    core::GitHubApi(m_http, m_token).fetchUser(this, [this, login](const core::GitHubUser &fresh, const core::GitHubError &error) {
        if (error.isError())
            qCWarning(core::logNet).noquote() << "GitHub: reading the account failed, kind" << int(error.kind) << error.message;
        else
            qCInfo(core::logNet) << "GitHub: account details read";
        if (m_user.login != login)
            return;
        if (error.kind == core::GitHubError::Kind::SignedOut) {
            signOut(); // the access was revoked on github.com
            return;
        }
        if (!error.isError() && fresh.login == login)
            setUser(fresh);
    });
}

void GitHubSession::ensureDetails()
{
    if (!isSignedIn() || m_user.id != 0 || m_readingToken)
        return;
    // The person is looking at their account: worth asking the keychain once more if it said no.
    if (const std::optional<QString> known = token(); known && !known->isEmpty())
        refreshUser(m_user.login);
}

void GitHubSession::reload()
{
    m_user = {};
    m_avatar = {};
    m_readingToken = false;
    holdToken({});
    core::GitCredentials::setGitHubLogin({});
    emit changed();
    restore();
}

void GitHubSession::completeSignIn(const QString &token, std::function<void(const QString &problem)> done)
{
    core::GitHubApi(m_http, token).fetchUser(this, [this, token, done](const core::GitHubUser &user,
                                                                       const core::GitHubError &error) {
        if (error.isError() || !user.isValid()) {
            done(error.kind == core::GitHubError::Kind::Offline
                     ? core::L(QStringLiteral("session.giteaseCouldntReachGithubCheckInternet"))
                     : core::L(QStringLiteral("session.githubDidntAcceptSignPleaseTry")));
            return;
        }
        if (!m_platform.storeSecret(keychainService(), user.login, token.toUtf8())) {
            done(core::L(QStringLiteral("session.giteaseCouldntSaveSignComputersPassword")));
            return;
        }
        if (isSignedIn() && m_user.login != user.login && (!m_inUseElsewhere || !m_inUseElsewhere(m_user.login)))
            m_platform.deleteSecret(keychainService(), m_user.login);
        m_settings.setGitHubLogin(user.login);
        m_settings.setGitHubLastLogin({});
        setUser(user);
        holdToken(token);
        done({});
    });
}

void GitHubSession::connectForOtherProfile(const QString &token,
                                           std::function<void(const core::GitHubUser &user, const QString &problem)> done)
{
    core::GitHubApi(m_http, token).fetchUser(this, [this, token, done](const core::GitHubUser &user, const core::GitHubError &error) {
        if (error.isError() || !user.isValid()) {
            done({}, error.kind == core::GitHubError::Kind::Offline
                         ? core::L(QStringLiteral("session.giteaseCouldntReachGithubCheckInternet"))
                         : core::L(QStringLiteral("session.githubDidntAcceptSignPleaseTry")));
            return;
        }
        if (!m_platform.storeSecret(keychainService(), user.login, token.toUtf8())) {
            done({}, core::L(QStringLiteral("session.giteaseCouldntSaveSignComputersPassword")));
            return;
        }
        m_tokens.insert(user.login, token); // switching to that profile later asks the keychain nothing
        done(user, {});
    });
}

void GitHubSession::forgetToken(const QString &login)
{
    if (login.isEmpty())
        return;
    m_tokens.remove(login);
    m_platform.deleteSecret(keychainService(), login);
}

void GitHubSession::signOut()
{
    if (!isSignedIn())
        return;
    if (!m_inUseElsewhere || !m_inUseElsewhere(m_user.login))
        m_platform.deleteSecret(keychainService(), m_user.login);
    m_tokens.remove(m_user.login);
    m_settings.setGitHubLastLogin(m_user.login);
    m_settings.setGitHubLogin({});
    m_user = {};
    m_avatar = {};
    holdToken({});
    core::GitCredentials::setGitHubLogin({});
    emit changed();
}

void GitHubSession::removeAccount()
{
    signOut();
    m_settings.setGitHubLastLogin({});
    emit changed();
}

QString GitHubSession::signedOutLogin() const
{
    return isSignedIn() ? QString() : m_settings.gitHubLastLogin();
}

void GitHubSession::holdToken(const QString &token)
{
    m_token = token;
    if (!token.isEmpty() && isSignedIn())
        m_tokens.insert(m_user.login, token);
    core::CredentialChannel::instance().setToken(token);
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
        if (m_user.login != login || !response.ok() || !image.loadFromData(response.body)) {
            qCWarning(core::logNet) << "GitHub: the account picture could not be read";
            return;
        }
        m_avatar = roundAvatar(image);
        emit changed();
    });
}

} // namespace gitease::ui
