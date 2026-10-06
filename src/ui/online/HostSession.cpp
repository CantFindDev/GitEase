#include "ui/online/HostSession.h"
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
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrent>

#include <algorithm>

namespace gitease::ui {
namespace {

/// How long after a failed renewal (no internet) it is tried again.
constexpr int kRenewRetryMs = 60 * 1000;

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

HostSession::HostSession(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http,
                         core::Host host, QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_http(http)
    , m_host(std::move(host))
    , m_renewal(new QTimer(this))
{
    m_renewal->setSingleShot(true);
    connect(m_renewal, &QTimer::timeout, this, &HostSession::renew);
}

QString HostSession::settingsPrefix() const
{
    return m_host.settingsKey();
}

QString HostSession::logPrefix() const
{
    return m_host.displayName() + QLatin1Char(':');
}

std::optional<QString> HostSession::token() const
{
    if (!isSignedIn())
        return std::nullopt;
    if (m_token.isEmpty()) {
        // Still being read at start: wait for that answer rather than asking the keychain twice.
        if (m_readingToken)
            return std::nullopt;
        // The keychain said no at start: ask once more now that something the person did needs it.
        const std::optional<QByteArray> secret = m_platform.readSecret(m_host.keychainService(), m_user.login);
        if (!secret)
            return std::nullopt;
        m_token = core::HostToken::parse(*secret);
        m_tokens.insert(m_user.login, m_token);
        core::CredentialChannel::instance().setToken(m_host.id(), m_token.access);
    }
    return m_token.access;
}

std::unique_ptr<core::IHostApi> HostSession::api() const
{
    const std::optional<QString> held = token();
    if (!held || held->isEmpty())
        return {};
    return m_host.api(m_http, *held);
}

void HostSession::restore()
{
    const QString login = m_settings.accountLogin(settingsPrefix());
    if (login.isEmpty())
        return;
    // Signed in from the first moment: the sign-in stays until the person signs out or the host takes
    // the access back. The token comes from the keychain in the background, because macOS may stop to
    // ask about the keychain first, and the window must not wait for that answer.
    core::HostAccount user;
    user.login = login;
    setUser(user);
    if (const core::HostToken known = m_tokens.value(login); !known.isEmpty()) {
        holdToken(known); // read earlier this launch, for this or another profile
        refreshUser(login);
        return;
    }
    const platform::IPlatform *platform = &m_platform;
    const QString service = m_host.keychainService();
    m_readingToken = true;
    core::CredentialChannel::instance().setWaiting(m_host.id()); // git's helpers wait for this one read
    auto *reading = new QFutureWatcher<std::optional<QByteArray>>(this);
    connect(reading, &QFutureWatcher<std::optional<QByteArray>>::finished, this, [this, reading, login] {
        const std::optional<QByteArray> secret = reading->result();
        reading->deleteLater();
        m_readingToken = false;
        if (m_user.login != login)
            return; // signed out or switched meanwhile
        if (!secret) {
            qCWarning(core::logNet).noquote() << logPrefix() << "the keychain gave no sign-in for this account (denied or missing)";
            // Denied or not reachable now: still signed in. Waiting helpers get no answer, so
            // background work fails quietly; something the person starts asks the keychain again.
            core::CredentialChannel::instance().setToken(m_host.id(), {});
            return;
        }
        holdToken(core::HostToken::parse(*secret));
        if (m_token.needsRenewal(QDateTime::currentDateTimeUtc())) {
            renew(); // reads the account once the new sign-in is there
            return;
        }
        refreshUser(login);
        emit changed();
    });
    reading->setFuture(QtConcurrent::run([platform, service, login] { return platform->readSecret(service, login); }));
}

void HostSession::refreshUser(const QString &login)
{
    if (!m_host.hasApi())
        return; // a plain Git server knows nothing more than the user name
    m_host.api(m_http, m_token.access)->fetchUser(this, [this, login](const core::HostAccount &fresh, const core::HostError &error) {
        if (error.isError())
            qCWarning(core::logNet).noquote() << logPrefix() << "reading the account failed, kind" << int(error.kind) << error.message;
        else
            qCInfo(core::logNet).noquote() << logPrefix() << "account details read";
        if (m_user.login != login)
            return;
        if (error.kind == core::HostError::Kind::SignedOut) {
            if (!m_token.refresh.isEmpty()) {
                renew(); // an ended GitLab sign-in: a renewal may still bring it back
                return;
            }
            signOut(); // the access was revoked on the host
            return;
        }
        if (!error.isError() && fresh.login == login)
            setUser(fresh);
    });
}

void HostSession::renew()
{
    if (!isSignedIn() || m_token.refresh.isEmpty())
        return;
    const QString login = m_user.login;
    core::CredentialChannel::instance().setWaiting(m_host.id()); // git waits for the new one rather than failing
    m_host.renew(m_http, m_token, this, [this, login](const core::HostToken &fresh, const core::HostError &error) {
        if (m_user.login != login)
            return;
        if (error.kind == core::HostError::Kind::SignedOut) {
            qCWarning(core::logNet).noquote() << logPrefix() << "the sign-in could not be renewed; signing out";
            signOut();
            return;
        }
        if (error.isError() || fresh.isEmpty()) {
            qCWarning(core::logNet).noquote() << logPrefix() << "renewing the sign-in failed for now:" << error.message;
            core::CredentialChannel::instance().setToken(m_host.id(), m_token.access);
            m_renewal->start(kRenewRetryMs);
            return;
        }
        // The old refresh part is used up: the keychain must have the new one before anything else.
        if (!m_platform.storeSecret(m_host.keychainService(), login, fresh.serialize()))
            qCWarning(core::logNet).noquote() << logPrefix() << "the renewed sign-in could not be saved in the keychain";
        holdToken(fresh);
        if (m_user.id == 0)
            refreshUser(login);
        emit changed();
    });
}

void HostSession::ensureDetails()
{
    if (!isSignedIn() || m_user.id != 0 || m_readingToken)
        return;
    // The person is looking at their account: worth asking the keychain once more if it said no.
    if (const std::optional<QString> known = token(); known && !known->isEmpty())
        refreshUser(m_user.login);
}

void HostSession::reload()
{
    m_user = {};
    m_avatar = {};
    m_readingToken = false;
    holdToken({});
    core::GitCredentials::setAccount(m_host.id(), {}, {}, m_host.isPlainHttp());
    emit changed();
    restore();
}

void HostSession::whoIsIt(const core::HostToken &token, std::function<void(const core::HostAccount &, const core::HostError &)> answer)
{
    if (const std::unique_ptr<core::IHostApi> api = m_host.api(m_http, token.access)) {
        api->fetchUser(this, std::move(answer));
        return;
    }
    // A plain Git server has nothing to ask: the account is the user name typed with the password,
    // and git finds out whether they are right at the first sync.
    core::HostAccount user;
    user.login = token.user.trimmed();
    user.name = user.login;
    answer(user, {});
}

void HostSession::completeSignIn(const core::HostToken &token, std::function<void(const QString &problem)> done)
{
    whoIsIt(token, [this, token, done](const core::HostAccount &user, const core::HostError &error) {
        const QVariantMap host{{QStringLiteral("host"), m_host.displayName()}};
        if (error.isError() || !user.isValid()) {
            done(error.kind == core::HostError::Kind::Offline ? core::L(QStringLiteral("session.couldntReachHost"), host)
                                                               : core::L(QStringLiteral("session.hostDidntAcceptSignIn"), host));
            return;
        }
        if (!m_platform.storeSecret(m_host.keychainService(), user.login, token.serialize())) {
            done(core::L(QStringLiteral("session.giteaseCouldntSaveSignComputersPassword")));
            return;
        }
        if (isSignedIn() && m_user.login != user.login && (!m_inUseElsewhere || !m_inUseElsewhere(m_user.login)))
            m_platform.deleteSecret(m_host.keychainService(), m_user.login);
        m_settings.setAccountLogin(settingsPrefix(), user.login);
        m_settings.setAccountLastLogin(settingsPrefix(), {});
        setUser(user);
        holdToken(token);
        done({});
    });
}

void HostSession::connectForOtherProfile(const core::HostToken &token,
                                         std::function<void(const core::HostAccount &user, const QString &problem)> done)
{
    whoIsIt(token, [this, token, done](const core::HostAccount &user, const core::HostError &error) {
        const QVariantMap host{{QStringLiteral("host"), m_host.displayName()}};
        if (error.isError() || !user.isValid()) {
            done({}, error.kind == core::HostError::Kind::Offline ? core::L(QStringLiteral("session.couldntReachHost"), host)
                                                                   : core::L(QStringLiteral("session.hostDidntAcceptSignIn"), host));
            return;
        }
        if (!m_platform.storeSecret(m_host.keychainService(), user.login, token.serialize())) {
            done({}, core::L(QStringLiteral("session.giteaseCouldntSaveSignComputersPassword")));
            return;
        }
        m_tokens.insert(user.login, token); // switching to that profile later asks the keychain nothing
        done(user, {});
    });
}

void HostSession::forgetToken(const QString &login)
{
    if (login.isEmpty())
        return;
    m_tokens.remove(login);
    m_platform.deleteSecret(m_host.keychainService(), login);
}

void HostSession::signOut()
{
    if (!isSignedIn())
        return;
    if (!m_inUseElsewhere || !m_inUseElsewhere(m_user.login))
        m_platform.deleteSecret(m_host.keychainService(), m_user.login);
    m_tokens.remove(m_user.login);
    m_settings.setAccountLastLogin(settingsPrefix(), m_user.login);
    m_settings.setAccountLogin(settingsPrefix(), {});
    m_user = {};
    m_avatar = {};
    holdToken({});
    core::GitCredentials::setAccount(m_host.id(), {}, {}, m_host.isPlainHttp());
    emit changed();
}

void HostSession::removeAccount()
{
    signOut();
    m_settings.setAccountLastLogin(settingsPrefix(), {});
    emit changed();
}

QString HostSession::signedOutLogin() const
{
    return isSignedIn() ? QString() : m_settings.accountLastLogin(settingsPrefix());
}

void HostSession::holdToken(const core::HostToken &token)
{
    m_token = token;
    if (!token.isEmpty() && isSignedIn())
        m_tokens.insert(m_user.login, token);
    core::CredentialChannel::instance().setToken(m_host.id(), token.access);
    m_renewal->stop();
    if (!token.isEmpty() && token.expiresAt.isValid() && !token.refresh.isEmpty()) {
        // A few minutes before it ends; at once when that is already past.
        const qint64 wait = QDateTime::currentDateTimeUtc().msecsTo(token.expiresAt) - qint64(5) * 60 * 1000;
        m_renewal->start(int(std::clamp<qint64>(wait, 0, qint64(24) * 60 * 60 * 1000)));
    }
}

void HostSession::setUser(const core::HostAccount &user)
{
    const bool newAvatar = user.avatarUrl != m_user.avatarUrl;
    m_user = user;
    core::GitCredentials::setAccount(m_host.id(), user.login, m_host.gitUserName(user.login), m_host.isPlainHttp());
    emit changed();
    if (newAvatar)
        loadAvatar();
}

void HostSession::loadAvatar()
{
    if (m_user.avatarUrl.isEmpty())
        return;
    core::HttpRequest request;
    request.url = QUrl(m_user.avatarUrl);
    if (m_host.isGitHubCom()) {
        QUrlQuery query(request.url);
        query.addQueryItem(QStringLiteral("s"), QStringLiteral("64"));
        request.url.setQuery(query);
    }
    const QString login = m_user.login;
    m_http.send(request, this, [this, login](const core::HttpResponse &response) {
        QImage image;
        if (m_user.login != login || !response.ok() || !image.loadFromData(response.body)) {
            qCWarning(core::logNet).noquote() << logPrefix() << "the account picture could not be read";
            return;
        }
        m_avatar = roundAvatar(image);
        emit changed();
    });
}

} // namespace gitease::ui
