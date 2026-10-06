#include "ui/shell/Profile.h"

#include "app/settings/AppSettings.h"
#include "app/settings/RecentReposStore.h"
#include "core/host/Host.h"
#include "core/process/GitIdentity.h"
#include "core/model/Presence.h"
#include "core/notes/Notes.h"
#include "ui/components/AvatarPictures.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "core/github/HttpClient.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace gitease::ui {
namespace {

Profile *g_profile = nullptr;

/// The side of the square picture GitEase keeps and shares, in pixels: sharp at the largest avatar
/// on a high-density screen, small enough for every status update.
constexpr int kPictureSide = 128;

/// `image` cut to its centre square and scaled to kPictureSide.
QImage centreSquare(const QImage &image)
{
    const int side = std::min(image.width(), image.height());
    const QImage square = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
    return square.scaled(kPictureSide, kPictureSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

/// `picture` as PNG bytes, or empty when it is null or too big to share.
QByteArray pngOf(const QPixmap &picture)
{
    if (picture.isNull())
        return {};
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "PNG");
    return bytes.size() <= core::Presence::kPictureMaxBytes ? bytes : QByteArray();
}

} // namespace

Profile &Profile::instance()
{
    Q_ASSERT(g_profile);
    return *g_profile;
}

void Profile::install(app::AppSettings &settings, Connections &connections, QObject *parent)
{
    if (!g_profile)
        g_profile = new Profile(settings, connections, parent);
}

Profile::Profile(app::AppSettings &settings, Connections &connections, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_connections(connections)
    , m_session(connections.gitHub())
{
    connect(&m_session, &HostSession::changed, this, [this] {
        keepConnectionPicture(m_session);
        keepGitHubIdentity();
        if (pictureSource() == QLatin1String("github"))
            reload();
    });
    connect(&m_connections, &Connections::changed, this, [this] {
        for (const HostSession *gitLab : m_connections.gitLabs())
            keepConnectionPicture(*gitLab);
        keepGitLabIdentities();
        if (pictureSource().startsWith(QLatin1StringView("gitlab/")))
            reload();
    });
    reload();
}

void Profile::useProfiles(app::ProfileStore &store, app::RecentReposStore &recentRepos)
{
    m_store = &store;
    m_recentRepos = &recentRepos;
    const QString id = store.ensureProfile();
    // A picture chosen before profiles existed belongs to the first profile.
    const QString legacy = folderOf(QString()) + QStringLiteral("/picture.png");
    if (QFile::exists(legacy) && QDir().mkpath(folderOf(id)) && !QFile::exists(customPicturePath()))
        QFile::rename(legacy, customPicturePath());
    m_session.setLoginInUseElsewhere([this](const QString &login) { return loginUsedByOther(activeId(), login); });
    giveKinds();
    applyActive();
    reload();
}

QString Profile::folderOf(const QString &id) const
{
    const QDir data(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    return id.isEmpty() ? data.filePath(QStringLiteral("profile")) : data.filePath(QStringLiteral("profiles/") + id);
}

QString Profile::customPicturePath() const
{
    return folderOf(m_store ? activeId() : QString()) + QStringLiteral("/picture.png");
}

void Profile::giveKinds()
{
    for (const app::ProfileRecord &record : m_store->profiles()) {
        if (m_store->value(record.id, QStringLiteral("profile/kind")).isValid())
            continue;
        const QString source = identitySource(record.id);
        if (source != QLatin1String("custom")) {
            const app::ProfileRecord shown = withSourceIdentity(record);
            m_store->update({record.id, record.label, shown.name, shown.email});
            m_store->setValue(record.id, QStringLiteral("identity/source"), QStringLiteral("custom"));
        }
        const QString picture = m_store->value(record.id, QStringLiteral("profile/picture"), QStringLiteral("github")).toString();
        if (picture != QLatin1String("custom") && picture != QLatin1String("none")) {
            const QString from = connectionPicturePath(record.id, picture);
            const QString to = folderOf(record.id) + QStringLiteral("/picture.png");
            QFile::remove(to);
            const bool kept = QFile::copy(from, to);
            m_store->setValue(record.id, QStringLiteral("profile/picture"), kept ? QStringLiteral("custom") : QStringLiteral("none"));
        }
        m_store->setValue(record.id, QStringLiteral("profile/kind"), core::profileKindName(core::ProfileKind::Workspace));
    }
}

core::ProfileKind Profile::kindOf(const QString &id) const
{
    return m_store ? core::profileKindFromName(m_store->value(id, QStringLiteral("profile/kind")).toString()) : core::ProfileKind::Workspace;
}

void Profile::setKind(const QString &id, core::ProfileKind kind)
{
    if (!m_store || !m_store->contains(id))
        return;
    m_store->setValue(id, QStringLiteral("profile/kind"), core::profileKindName(kind));
    if (id == activeId())
        m_connections.setKind(kind);
    emit profilesChanged();
}

void Profile::applyActive()
{
    const app::ProfileRecord record = active();
    m_connections.setKind(kindOf(record.id));
    const QString scope = app::ProfileStore::scope(record.id);
    m_settings.setProfileScope(scope);
    m_recentRepos->setScope(scope);
    core::GitIdentity::set(record.name, record.email);
    m_name = record.name;
    m_email = record.email;
}

QList<app::ProfileRecord> Profile::profiles() const
{
    QList<app::ProfileRecord> list;
    if (m_store) {
        for (const app::ProfileRecord &record : m_store->profiles())
            list.append(withSourceIdentity(record));
    }
    return list;
}

app::ProfileRecord Profile::typedRecord(const QString &id) const
{
    return m_store ? m_store->profile(id) : app::ProfileRecord{{}, {}, m_name, m_email};
}

QString Profile::identitySource(const QString &id) const
{
    return m_store ? m_store->value(id, QStringLiteral("identity/source"), QStringLiteral("custom")).toString() : QStringLiteral("custom");
}

void Profile::setIdentitySource(const QString &id, const QString &source)
{
    if (!m_store || !m_store->contains(id) || identitySource(id) == source)
        return;
    m_store->setValue(id, QStringLiteral("identity/source"), source);
    if (id == activeId()) {
        const app::ProfileRecord record = active();
        core::GitIdentity::set(record.name, record.email);
        setIdentity(record.name, record.email);
    }
    emit profilesChanged();
}

std::pair<QString, QString> Profile::connectionIdentity(const QString &id, const QString &source) const
{
    // A connection keeps them under its own settings key: "github", or "gitlab/<host>".
    if (!m_store || source.isEmpty() || source == QLatin1String("custom"))
        return {};
    return {m_store->value(id, source + QStringLiteral("/name")).toString(), m_store->value(id, source + QStringLiteral("/email")).toString()};
}

app::ProfileRecord Profile::withSourceIdentity(app::ProfileRecord record) const
{
    const QString source = identitySource(record.id);
    if (source == QLatin1String("custom"))
        return record;
    const auto [name, email] = connectionIdentity(record.id, source);
    if (!name.isEmpty() && !email.isEmpty()) {
        record.name = name;
        record.email = email;
    }
    return record;
}

void Profile::keepGitHubIdentity()
{
    keepIdentityOf(m_session);
}

void Profile::keepGitLabIdentities()
{
    if (!m_store || !m_connections.isLoaded())
        return;
    for (HostSession *session : m_connections.gitLabs())
        keepIdentityOf(*session);
    // A GitLab removed from the profile takes its name, email and picture with it.
    const QString id = activeId();
    for (const QString &source : {identitySource(id), pictureSource()}) {
        if (!source.startsWith(QLatin1StringView("gitlab/")) || m_connections.forHost(source.mid(7)))
            continue;
        forgetConnection(id, source);
    }
}

void Profile::forgetConnection(const QString &id, const QString &prefix)
{
    m_store->setValue(id, prefix + QStringLiteral("/name"), QVariant());
    m_store->setValue(id, prefix + QStringLiteral("/email"), QVariant());
    if (identitySource(id) == prefix) {
        m_store->setValue(id, QStringLiteral("identity/source"), QStringLiteral("custom"));
        const app::ProfileRecord record = active();
        core::GitIdentity::set(record.name, record.email);
        setIdentity(record.name, record.email);
    }
    if (pictureSource() == prefix) {
        m_settings.setPictureSource(QStringLiteral("none"));
        reload();
    }
    emit profilesChanged();
}

void Profile::keepIdentityOf(const HostSession &session)
{
    if (!m_store)
        return;
    const QString prefix = session.settingsPrefix();
    if (!session.isSignedIn() && session.signedOutLogin().isEmpty()) {
        // The connection was removed: its name and email go with it, and what was typed is used again.
        const QString id = activeId();
        if (connectionIdentity(id, prefix).first.isEmpty())
            return;
        m_store->setValue(id, prefix + QStringLiteral("/name"), QVariant());
        m_store->setValue(id, prefix + QStringLiteral("/email"), QVariant());
        if (identitySource(id) == prefix) {
            m_store->setValue(id, QStringLiteral("identity/source"), QStringLiteral("custom"));
            const app::ProfileRecord record = active();
            core::GitIdentity::set(record.name, record.email);
            setIdentity(record.name, record.email);
        }
        emit profilesChanged();
        return;
    }
    if (!session.isSignedIn())
        return;
    const core::HostAccount &user = session.user();
    if (user.id == 0)
        return; // only the login is known until the host answers
    const QString id = activeId();
    const QString name = user.name.isEmpty() ? user.login : user.name;
    const QString email = user.email.isEmpty() ? user.noReplyEmail() : user.email;
    if (connectionIdentity(id, prefix) == std::pair(name, email))
        return;
    m_store->setValue(id, prefix + QStringLiteral("/name"), name);
    m_store->setValue(id, prefix + QStringLiteral("/email"), email);
    if (identitySource(id) == prefix) {
        core::GitIdentity::set(name, email);
        setIdentity(name, email);
    }
    emit profilesChanged();
}

QString Profile::activeId() const
{
    return m_store ? m_store->activeId() : QString();
}

app::ProfileRecord Profile::active() const
{
    return m_store ? withSourceIdentity(m_store->profile(m_store->activeId())) : app::ProfileRecord{{}, {}, m_name, m_email};
}

QString Profile::gitHubLoginOf(const QString &id) const
{
    if (!m_store)
        return m_settings.gitHubLogin();
    const QString login = m_store->value(id, QStringLiteral("github/login")).toString();
    return login.isEmpty() ? m_store->value(id, QStringLiteral("github/lastLogin")).toString() : login;
}

bool Profile::loginUsedByOther(const QString &id, const QString &login) const
{
    for (const app::ProfileRecord &other : m_store ? m_store->profiles() : QList<app::ProfileRecord>()) {
        if (other.id != id && gitHubLoginOf(other.id).compare(login, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

bool Profile::isGitHubSignedIn(const QString &id) const
{
    if (!m_store || id == activeId())
        return m_session.isSignedIn();
    return !m_store->value(id, QStringLiteral("github/login")).toString().isEmpty();
}

void Profile::connectGitHub(const QString &id, const core::HostAccount &user)
{
    if (!m_store || !m_store->contains(id) || id == activeId())
        return;
    m_store->setValue(id, QStringLiteral("github/login"), user.login);
    m_store->setValue(id, QStringLiteral("github/lastLogin"), QVariant());
    m_store->setValue(id, QStringLiteral("github/name"), user.name.isEmpty() ? user.login : user.name);
    m_store->setValue(id, QStringLiteral("github/email"), user.email.isEmpty() ? user.noReplyEmail() : user.email);
    fetchConnectionPicture(id, core::Host::gitHub(), user.avatarUrl);
    emit profilesChanged();
}

void Profile::signOutGitHub(const QString &id)
{
    if (!m_store || id == activeId()) {
        m_session.signOut();
        return;
    }
    const QString login = m_store->value(id, QStringLiteral("github/login")).toString();
    if (login.isEmpty())
        return;
    if (!loginUsedByOther(id, login))
        m_session.forgetToken(login);
    m_store->setValue(id, QStringLiteral("github/lastLogin"), login);
    m_store->setValue(id, QStringLiteral("github/login"), QVariant());
    emit profilesChanged();
}

void Profile::removeGitHub(const QString &id)
{
    if (!m_store || id == activeId()) {
        m_session.removeAccount();
        return;
    }
    signOutGitHub(id);
    for (const char *key : {"github/lastLogin", "github/name", "github/email"})
        m_store->setValue(id, QString::fromLatin1(key), QVariant());
    m_store->setValue(id, QStringLiteral("identity/source"), QStringLiteral("custom"));
    QFile::remove(folderOf(id) + QStringLiteral("/github.png"));
    emit profilesChanged();
}

QList<core::Host> Profile::serversOf(const QString &id) const
{
    QList<core::Host> servers;
    if (!m_store)
        return servers;
    for (const QString &entry : m_store->value(id, QStringLiteral("gitlab/servers")).toStringList()) {
        if (const core::Host host = core::Host::fromStored(entry); host.isValid())
            servers.append(host);
    }
    return servers;
}

QString Profile::gitLabLoginOf(const QString &id, const QString &hostId) const
{
    if (!m_store)
        return {};
    const QString prefix = QStringLiteral("gitlab/") + hostId;
    const QString login = m_store->value(id, prefix + QStringLiteral("/login")).toString();
    return login.isEmpty() ? m_store->value(id, prefix + QStringLiteral("/lastLogin")).toString() : login;
}

bool Profile::gitLabLoginUsedByOther(const QString &id, const QString &hostId, const QString &login) const
{
    if (!m_store || login.isEmpty())
        return false;
    const QList<app::ProfileRecord> others = m_store->profiles();
    return std::any_of(others.cbegin(), others.cend(), [&](const app::ProfileRecord &other) {
        return other.id != id && gitLabLoginOf(other.id, hostId).compare(login, Qt::CaseInsensitive) == 0;
    });
}

void Profile::connectGitLab(const QString &id, const core::Host &host, const core::HostAccount &user)
{
    if (!m_store || !m_store->contains(id) || id == activeId())
        return;
    QStringList servers = m_store->value(id, QStringLiteral("gitlab/servers")).toStringList();
    const bool known = std::any_of(servers.cbegin(), servers.cend(), [&host](const QString &entry) {
        return core::Host::fromStored(entry).id().compare(host.id(), Qt::CaseInsensitive) == 0;
    });
    if (!known) {
        servers.append(host.stored());
        m_store->setValue(id, QStringLiteral("gitlab/servers"), servers);
    }
    const QString prefix = QStringLiteral("gitlab/") + host.id();
    m_store->setValue(id, prefix + QStringLiteral("/login"), user.login);
    m_store->setValue(id, prefix + QStringLiteral("/lastLogin"), QVariant());
    m_store->setValue(id, prefix + QStringLiteral("/name"), user.name.isEmpty() ? user.login : user.name);
    m_store->setValue(id, prefix + QStringLiteral("/email"), user.email.isEmpty() ? user.noReplyEmail() : user.email);
    fetchConnectionPicture(id, host, user.avatarUrl);
    emit profilesChanged();
}

void Profile::removeGitLabFor(const QString &id, const QString &hostId)
{
    if (!m_store || id == activeId())
        return;
    QStringList servers = m_store->value(id, QStringLiteral("gitlab/servers")).toStringList();
    core::Host removed;
    servers.removeIf([&hostId, &removed](const QString &entry) {
        const core::Host host = core::Host::fromStored(entry);
        if (host.id().compare(hostId, Qt::CaseInsensitive) != 0)
            return false;
        removed = host;
        return true;
    });
    m_store->setValue(id, QStringLiteral("gitlab/servers"), servers.isEmpty() ? QVariant() : QVariant(servers));
    const QString prefix = QStringLiteral("gitlab/") + hostId;
    const QString login = m_store->value(id, prefix + QStringLiteral("/login")).toString();
    // The token stays while another profile signs in to the same account there.
    if (!login.isEmpty() && !gitLabLoginUsedByOther(id, hostId, login) && removed.isValid())
        m_connections.detachedSession(removed)->forgetToken(login);
    for (const char *key : {"/login", "/lastLogin", "/name", "/email"})
        m_store->setValue(id, prefix + QString::fromLatin1(key), QVariant());
    if (identitySource(id) == prefix)
        m_store->setValue(id, QStringLiteral("identity/source"), QStringLiteral("custom"));
    if (m_store->value(id, QStringLiteral("profile/picture")).toString() == prefix)
        m_store->setValue(id, QStringLiteral("profile/picture"), QStringLiteral("none"));
    QFile::remove(connectionPicturePath(id, prefix));
    emit profilesChanged();
}

QString Profile::connectionPicturePath(const QString &id, const QString &prefix) const
{
    // "github" → github.png (as before profiles had GitLabs), "gitlab/<host>" → gitlab-<host>.png.
    QString name = prefix;
    name.replace(QLatin1Char('/'), QLatin1Char('-')).replace(QLatin1Char(':'), QLatin1Char('_'));
    return folderOf(id) + QLatin1Char('/') + name + QStringLiteral(".png");
}

void Profile::fetchAccountPicture(const core::Host &host, const QString &avatarUrl, QObject *context,
                                  std::function<void(const QPixmap &picture)> done) const
{
    if (avatarUrl.isEmpty()) {
        done({});
        return;
    }
    core::HttpRequest request;
    // GitHub sends a small one when asked; GitLab's address is already the picture.
    request.url = QUrl(host.isGitHubCom() ? avatarUrl + QStringLiteral("&s=128") : avatarUrl);
    m_session.http().send(request, context, [done = std::move(done)](const core::HttpResponse &response) {
        QImage image;
        done(response.ok() && image.loadFromData(response.body) ? QPixmap::fromImage(centreSquare(image)) : QPixmap());
    });
}

void Profile::fetchConnectionPicture(const QString &id, const core::Host &host, const QString &avatarUrl)
{
    const QString prefix = host.settingsKey();
    fetchAccountPicture(host, avatarUrl, this, [this, id, prefix](const QPixmap &picture) {
        if (picture.isNull() || !QDir().mkpath(folderOf(id)))
            return;
        picture.save(connectionPicturePath(id, prefix), "PNG");
        emit profilesChanged();
    });
}

bool Profile::askAtStart() const
{
    return m_store && m_store->askAtStart();
}

void Profile::setAskAtStart(bool ask)
{
    if (m_store)
        m_store->setAskAtStart(ask);
}

QString Profile::createProfile(const QString &label, const QString &name, const QString &email)
{
    if (!m_store)
        return {};
    const QString id = m_store->create(label, name, email);
    emit profilesChanged();
    return id;
}

void Profile::saveProfile(const app::ProfileRecord &record)
{
    if (!m_store || !m_store->contains(record.id))
        return;
    m_store->update(record);
    if (record.id == activeId()) {
        const app::ProfileRecord used = active();
        core::GitIdentity::set(used.name, used.email);
        setIdentity(used.name, used.email);
    }
    emit profilesChanged();
}

void Profile::saveIdentity(const QString &label, const QString &name, const QString &email)
{
    if (!m_store) {
        setIdentity(name, email);
        return;
    }
    saveProfile({activeId(), label, name, email});
    setIdentitySource(activeId(), QStringLiteral("custom")); // what was typed is what's used
}

void Profile::fillEmptyIdentity(const QString &name, const QString &email)
{
    const app::ProfileRecord record = typedRecord(activeId());
    if (!m_store || (!record.name.isEmpty() && !record.email.isEmpty()))
        return;
    saveProfile({record.id, record.label, record.name.isEmpty() ? name : record.name, record.email.isEmpty() ? email : record.email});
}

void Profile::removeProfile(const QString &id)
{
    if (!m_store || id == activeId() || !m_store->contains(id))
        return;
    QDir(folderOf(id)).removeRecursively();
    m_store->remove(id);
    emit profilesChanged();
}

void Profile::activate(const QString &id)
{
    if (!m_store || !m_store->contains(id) || id == activeId())
        return;
    m_store->setActiveId(id);
    applyActive();
    m_connections.reload();
    reload();
    emit activeChanged();
}

QPixmap Profile::pictureOf(const QString &id) const
{
    if (m_store && id == activeId())
        return m_picture;
    const QString source = m_store ? m_store->value(id, QStringLiteral("profile/picture"), QStringLiteral("github")).toString() : QString();
    QPixmap picture;
    if (const QByteArray gif = source == QLatin1String("custom") ? pictureGifOf(id) : QByteArray(); !gif.isEmpty())
        return AvatarPictures::instance().fromBytes(gif);
    if (source == QLatin1String("custom"))
        picture.load(folderOf(id) + QStringLiteral("/picture.png"));
    else if (source != QLatin1String("none"))
        picture.load(connectionPicturePath(id, source));
    return picture;
}

QByteArray Profile::pictureGifOf(const QString &id) const
{
    QFile file(folderOf(id) + QStringLiteral("/picture.gif"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool Profile::useGifFor(const QString &id, const QByteArray &gif)
{
    const QPixmap first = AvatarPictures::instance().fromBytes(gif);
    // Its first frame as the usual picture too, then the GIF that moves.
    if (!m_store || first.isNull() || !usePictureFor(id, first))
        return false;
    QSaveFile file(folderOf(id) + QStringLiteral("/picture.gif"));
    if (!file.open(QIODevice::WriteOnly) || file.write(gif) != gif.size() || !file.commit())
        return false;
    if (id == activeId())
        reload();
    emit profilesChanged();
    return true;
}

QPixmap Profile::connectionPictureOf(const QString &id, const QString &prefix) const
{
    if (m_store && id == activeId()) {
        const QPixmap now = connectionPicture(prefix);
        if (!now.isNull())
            return now;
    }
    QPixmap picture;
    if (m_store && !id.isEmpty())
        picture.load(connectionPicturePath(id, prefix));
    return picture;
}

QString Profile::pictureSourceOf(const QString &id) const
{
    if (!m_store || id == activeId())
        return pictureSource();
    return m_store->value(id, QStringLiteral("profile/picture"), QStringLiteral("github")).toString();
}

QPixmap Profile::gitHubPictureOf(const QString &id) const
{
    if (m_store && id == activeId() && hasGitHubPicture())
        return gitHubPicture();
    QPixmap picture;
    if (m_store && !id.isEmpty())
        picture.load(folderOf(id) + QStringLiteral("/github.png"));
    return picture;
}

bool Profile::useImageFor(const QString &id, const QString &imagePath)
{
    if (m_store && id == activeId())
        return useImage(imagePath);
    return usePictureFor(id, squared(imagePath));
}

bool Profile::usePictureFor(const QString &id, const QPixmap &picture)
{
    if (!m_store || picture.isNull() || !QDir().mkpath(folderOf(id)) || !picture.save(folderOf(id) + QStringLiteral("/picture.png"), "PNG"))
        return false;
    QFile::remove(folderOf(id) + QStringLiteral("/picture.gif")); // a still picture replaces a moving one
    if (id == activeId()) {
        m_settings.setPictureSource(QStringLiteral("custom"));
        reload();
    } else {
        m_store->setValue(id, QStringLiteral("profile/picture"), QStringLiteral("custom"));
    }
    emit profilesChanged();
    return true;
}

void Profile::setPictureSourceFor(const QString &id, const QString &source)
{
    if (m_store && id == activeId()) {
        if (source == QLatin1String("none")) {
            removePicture();
        } else {
            m_settings.setPictureSource(source);
            reload();
            emit profilesChanged();
        }
        return;
    }
    if (m_store)
        m_store->setValue(id, QStringLiteral("profile/picture"), source);
    emit profilesChanged();
}

void Profile::keepConnectionPicture(const HostSession &session)
{
    if (!m_store)
        return;
    const QPixmap picture = connectionPicture(session.settingsPrefix());
    if (!picture.isNull() && QDir().mkpath(folderOf(activeId())))
        picture.save(connectionPicturePath(activeId(), session.settingsPrefix()), "PNG");
}

QString Profile::pictureSource() const
{
    return m_settings.pictureSource();
}

bool Profile::hasGitHubPicture() const
{
    return m_session.isSignedIn() && !m_session.avatar().isNull();
}

QPixmap Profile::gitHubPicture() const
{
    return hasGitHubPicture() ? QPixmap::fromImage(centreSquare(m_session.avatar().toImage())) : QPixmap();
}

QPixmap Profile::connectionPicture(const QString &prefix) const
{
    if (prefix == QLatin1String("github"))
        return gitHubPicture();
    const HostSession *session = prefix.startsWith(QLatin1StringView("gitlab/")) ? m_connections.forHost(prefix.mid(7)) : nullptr;
    if (!session || !session->isSignedIn() || session->avatar().isNull())
        return {};
    return QPixmap::fromImage(centreSquare(session->avatar().toImage()));
}

void Profile::setIdentity(const QString &name, const QString &email)
{
    if (name == m_name && email == m_email)
        return;
    const QString oldEmail = m_email;
    m_name = name;
    m_email = email;
    if (!oldEmail.isEmpty() && oldEmail.compare(email, Qt::CaseInsensitive) != 0)
        AvatarPictures::instance().set(core::noteUserId(oldEmail), {}, false);
    reload();
}

QPixmap Profile::squared(const QString &imagePath)
{
    const QImage image = readImage(imagePath);
    return image.isNull() ? QPixmap() : QPixmap::fromImage(centreSquare(image));
}

QImage Profile::readImage(const QString &imagePath)
{
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    return reader.read();
}

int Profile::pictureSide()
{
    return kPictureSide;
}

bool Profile::useImage(const QString &imagePath)
{
    const QPixmap picture = squared(imagePath);
    if (picture.isNull() || !QDir().mkpath(QFileInfo(customPicturePath()).absolutePath()) || !picture.save(customPicturePath(), "PNG"))
        return false;
    QFile::remove(QFileInfo(customPicturePath()).absolutePath() + QStringLiteral("/picture.gif"));
    m_settings.setPictureSource(QStringLiteral("custom"));
    reload();
    emit profilesChanged();
    return true;
}

void Profile::useGitHubPicture()
{
    m_settings.setPictureSource(QStringLiteral("github"));
    reload();
    emit profilesChanged();
}

void Profile::removePicture()
{
    m_settings.setPictureSource(QStringLiteral("none"));
    reload();
    emit profilesChanged();
}

QString Profile::soundTag() const
{
    const QDir folder(folderOf(m_store ? activeId() : QString()));
    QStringList found = folder.entryList({QStringLiteral("sound.*")}, QDir::Files);
    found.removeIf([](const QString &name) { return name.endsWith(QLatin1StringView(".new")); });
    return found.isEmpty() ? QString() : folder.filePath(found.constFirst());
}

bool Profile::useSound(const QString &soundPath)
{
    const QString name = core::Presence::soundFileName(QFileInfo(soundPath).suffix());
    const QDir folder(folderOf(m_store ? activeId() : QString()));
    if (name.isEmpty() || !QDir().mkpath(folder.path()))
        return false;
    const QString target = folder.filePath(name);
    const QString incoming = target + QStringLiteral(".new");
    QFile::remove(incoming);
    if (!QFile::copy(soundPath, incoming))
        return false;
    for (const QString &old : folder.entryList({QStringLiteral("sound.*")}, QDir::Files)) {
        if (!old.endsWith(QLatin1StringView(".new")))
            QFile::remove(folder.filePath(old));
    }
    if (!QFile::rename(incoming, target)) {
        QFile::remove(incoming);
        return false;
    }
    emit changed();
    return true;
}

void Profile::removeSound()
{
    const QDir folder(folderOf(m_store ? activeId() : QString()));
    const QStringList found = folder.entryList({QStringLiteral("sound.*")}, QDir::Files);
    for (const QString &file : found)
        QFile::remove(folder.filePath(file));
    if (!found.isEmpty())
        emit changed();
}

void Profile::reload()
{
    const QString source = pictureSource();
    QPixmap picture;
    const QByteArray gif = source == QLatin1String("custom") ? pictureGifOf(m_store ? activeId() : QString()) : QByteArray();
    if (!gif.isEmpty())
        picture = AvatarPictures::instance().fromBytes(gif); // moves wherever it is drawn
    else if (source == QLatin1String("custom"))
        picture.load(customPicturePath());
    else if (source != QLatin1String("none"))
        picture = connectionPicture(source); // "github" or "gitlab/<host>"
    m_picture = picture;
    // The team gets the moving one when it fits a presence record, else its first frame.
    m_bytes = !gif.isEmpty() && gif.size() <= core::Presence::kPictureMaxBytes ? gif : pngOf(picture);
    if (!m_email.isEmpty())
        AvatarPictures::instance().set(core::noteUserId(m_email), m_picture, false);
    emit changed();
}

} // namespace gitease::ui
