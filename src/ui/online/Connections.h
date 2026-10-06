#pragma once

#include "core/host/Host.h"

#include <QList>
#include <QObject>

#include <memory>

namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class HostSession;

/// The hosts the active profile is connected to (docs/08): GitHub always (signed in or not), and each
/// GitLab it added, gitlab.com or a server of its own. Each has its own HostSession. Dialogs ask here
/// for the session that fits a project's address, so none of them needs to know which host it is.
class Connections final : public QObject {
    Q_OBJECT
public:
    Connections(const platform::IPlatform &platform, app::AppSettings &settings, core::IHttpClient &http,
                QObject *parent = nullptr);
    ~Connections() override;

    core::IHttpClient &http() const { return m_http; }
    HostSession &gitHub() const { return *m_gitHub; }
    /// Every connection the active profile's kind allows, GitHub first, then the GitLabs in the order
    /// they were added. A GitLab profile has no GitHub here, a GitHub profile no GitLab.
    QList<HostSession *> sessions() const;
    /// The active profile's kind (Profile sets it), which decides the hosts it may sign in to.
    core::ProfileKind kind() const { return m_kind; }
    void setKind(core::ProfileKind kind);
    /// Whether the active profile may sign in to `host` (core::Host::allowedFor).
    bool allows(const core::Host &host) const;
    QList<HostSession *> gitLabs() const;
    /// The connection for host `id` ("gitlab.com"), or none; also one the profile's kind doesn't allow.
    HostSession *forHost(const QString &id) const;
    /// The connection whose host an https `remoteUrl` is on, or none (SSH, or a host not connected).
    HostSession *forRemote(const QString &remoteUrl) const;

    /// Adds the GitLab `host` to the profile (or gives the one already there) and returns its session.
    HostSession &addGitLab(const core::Host &host);
    /// Signs out of the GitLab `id` and forgets it for this profile.
    void removeGitLab(const QString &id);

    /// A session for `host` that belongs to no profile in use: for signing a profile that isn't active
    /// in to it (HostSession::connectForOtherProfile) or forgetting its token. Git isn't told about it.
    std::unique_ptr<HostSession> detachedSession(const core::Host &host) const;

    /// At start: picks up every connection's earlier sign-in.
    void restore();
    /// Whether the profile's GitLabs have been read (restore has run); before that, none is listed.
    bool isLoaded() const { return m_loaded; }
    /// Another profile became active: its GitLabs replace these, and every session picks up its account.
    void reload();

signals:
    /// A connection was added, removed or signed in or out.
    void changed();

private:
    /// Makes the sessions for the GitLabs the active profile has saved.
    void loadGitLabs();
    HostSession *makeSession(const core::Host &host);

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    core::IHttpClient &m_http;
    HostSession *m_gitHub;
    QList<HostSession *> m_gitLabs;
    bool m_loaded = false;
    core::ProfileKind m_kind = core::ProfileKind::Workspace;
};

} // namespace gitease::ui
