#include "ui/online/Connections.h"

#include "app/settings/AppSettings.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "ui/online/HostSession.h"

namespace gitease::ui {

Connections::Connections(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http, QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_http(http)
    , m_gitHub(makeSession(core::Host::gitHub()))
{
}

Connections::~Connections() = default;

HostSession *Connections::makeSession(const core::Host &host)
{
    // Looked after from now on: signed out until its sign-in is picked up, so git asks no one meanwhile.
    core::GitCredentials::setAccount(host.id(), {}, {});
    auto *session = new HostSession(m_platform, m_settings, m_http, host, this);
    connect(session, &HostSession::changed, this, &Connections::changed);
    return session;
}

QList<HostSession *> Connections::sessions() const
{
    QList<HostSession *> all = QList<HostSession *>{m_gitHub} + m_gitLabs;
    all.removeIf([this](const HostSession *session) { return !allows(session->host()); });
    return all;
}

void Connections::setKind(core::ProfileKind kind)
{
    if (kind == m_kind)
        return;
    m_kind = kind;
    emit changed();
}

bool Connections::allows(const core::Host &host) const
{
    QStringList held;
    for (const HostSession *gitLab : m_gitLabs)
        held.append(gitLab->host().id());
    return host.allowedFor(m_kind, held);
}

QList<HostSession *> Connections::gitLabs() const
{
    return m_gitLabs;
}

HostSession *Connections::forHost(const QString &id) const
{
    // Every connection the profile has, also one its kind doesn't use (it is being changed).
    for (HostSession *session : QList<HostSession *>{m_gitHub} + m_gitLabs) {
        if (session->host().id().compare(id, Qt::CaseInsensitive) == 0)
            return session;
    }
    return nullptr;
}

HostSession *Connections::forRemote(const QString &remoteUrl) const
{
    for (HostSession *session : sessions()) {
        if (session->host().owns(remoteUrl))
            return session;
    }
    return nullptr;
}

HostSession &Connections::addGitLab(const core::Host &host)
{
    if (HostSession *known = forHost(host.id()))
        return *known;
    QList<std::pair<QString, QString>> servers = m_settings.gitLabServers();
    servers.emplaceBack(host.address().toString(), host.clientId());
    m_settings.setGitLabServers(servers);
    HostSession *session = makeSession(host);
    m_gitLabs.append(session);
    emit changed();
    return *session;
}

void Connections::removeGitLab(const QString &id)
{
    HostSession *session = forHost(id);
    if (!session || session == m_gitHub)
        return;
    session->removeAccount();
    QList<std::pair<QString, QString>> servers = m_settings.gitLabServers();
    servers.removeIf([&id](const std::pair<QString, QString> &server) {
        return QUrl(server.first).host().compare(id, Qt::CaseInsensitive) == 0;
    });
    m_settings.setGitLabServers(servers);
    m_gitLabs.removeAll(session);
    core::GitCredentials::removeHost(id);
    session->deleteLater();
    emit changed();
}

void Connections::loadGitLabs()
{
    for (const auto &[address, clientId] : m_settings.gitLabServers()) {
        const core::Host host = core::Host::gitLab(QUrl(address), clientId);
        if (host.isValid() && !forHost(host.id()))
            m_gitLabs.append(makeSession(host));
    }
}

std::unique_ptr<HostSession> Connections::detachedSession(const core::Host &host) const
{
    return std::make_unique<HostSession>(m_platform, m_settings, m_http, host);
}

void Connections::restore()
{
    loadGitLabs(); // the active profile's, now that its settings are in use
    m_loaded = true;
    for (HostSession *session : sessions())
        session->restore();
}

void Connections::reload()
{
    for (HostSession *session : std::as_const(m_gitLabs)) {
        core::CredentialChannel::instance().setToken(session->host().id(), {});
        core::GitCredentials::removeHost(session->host().id());
        session->deleteLater();
    }
    m_gitLabs.clear();
    loadGitLabs();
    m_gitHub->reload();
    for (HostSession *session : std::as_const(m_gitLabs))
        session->restore();
    emit changed();
}

} // namespace gitease::ui
