#pragma once

#include "app/settings/ProfileStore.h"
#include "core/host/Host.h"

#include <QByteArray>
#include <QObject>
#include <QImage>
#include <QPixmap>

#include <functional>
#include <utility>

namespace gitease::app {
class AppSettings;
class RecentReposStore;
}

namespace gitease::ui {

class Connections;
class HostSession;

/// The person using GitEase now, across every window (docs/08): their name, email and picture, and
/// which of their profiles (work, school, ...) is active. The picture is the one they chose, else
/// their GitHub picture, else none (initials). It goes to the team inside their presence record, so
/// a change here is shared on the next status update. Without useProfiles (tests) there is one
/// unnamed profile and nothing to switch.
class Profile final : public QObject {
    Q_OBJECT
public:
    /// The one profile; `install` must have run first.
    static Profile &instance();
    /// Creates the profile from `settings`, following the GitHub connection for the GitHub picture.
    static void install(app::AppSettings &settings, Connections &connections, QObject *parent);

    /// Turns profiles on: makes the first one from what was saved before (once), and reads the
    /// active profile's settings, projects and git name and email from then on.
    void useProfiles(app::ProfileStore &store, app::RecentReposStore &recentRepos);
    bool hasProfiles() const { return m_store != nullptr; }
    /// GitHub and the GitLabs the profile in use is connected to.
    Connections &connections() const { return m_connections; }

    QString name() const { return m_name; }
    QString email() const { return m_email; }
    /// Who this person is, as git knows them in the project in front; shown, not saved.
    void setIdentity(const QString &name, const QString &email);
    /// Saves the active profile's label and typed name and email, and uses them from now on (rather
    /// than a connection's): its snapshots are saved with them in every project.
    void saveIdentity(const QString &label, const QString &name, const QString &email);
    /// Fills the active profile's name and email from git when it has none yet (the first profile).
    void fillEmptyIdentity(const QString &name, const QString &email);

    // ---- The profiles ----

    /// Every profile with the name and email it saves with: typed, or from a connected account.
    QList<app::ProfileRecord> profiles() const;
    QString activeId() const;
    /// The active profile, as profiles() gives it.
    app::ProfileRecord active() const;
    /// Profile `id` with the name and email typed for it, whatever its identity source.
    app::ProfileRecord typedRecord(const QString &id) const;
    /// Where profile `id` takes its name and email from: "custom" (typed) or a connection ("github").
    QString identitySource(const QString &id) const;
    void setIdentitySource(const QString &id, const QString &source);
    /// The name and email the connection `source` gives profile `id`, as last seen; empty when unknown.
    std::pair<QString, QString> connectionIdentity(const QString &id, const QString &source) const;
    /// What kind profile `id` is (a Workspace when it was made before kinds existed).
    core::ProfileKind kindOf(const QString &id) const;
    /// Makes profile `id` of `kind`; its name, email and picture then come from its one connection
    /// (GitHub or GitLab), or from what was typed and chosen (Workspace). Connections it no longer
    /// allows are left for the caller to remove.
    void setKind(const QString &id, core::ProfileKind kind);
    /// Makes a profile with its own git name and email and returns its id.
    QString createProfile(const QString &label, const QString &name, const QString &email);
    /// Saves another profile's label, name and email.
    void saveProfile(const app::ProfileRecord &record);
    /// Deletes a profile that isn't active, with its picture, projects list and connections.
    void removeProfile(const QString &id);
    /// Makes `id` the active profile. The windows must already be closed (WindowManager).
    void activate(const QString &id);
    /// Asks whichever window is in front to show the profile picker.
    void requestPicker() { emit pickerRequested(); }
    /// Whether the picker shows at start (Settings → Profiles).
    bool askAtStart() const;
    void setAskAtStart(bool ask);
    /// The GitHub account a profile is connected to, signed in or not; empty for none.
    QString gitHubLoginOf(const QString &id) const;
    /// Whether a profile other than `id` uses the GitHub account `login`.
    bool loginUsedByOther(const QString &id, const QString &login) const;
    /// Whether profile `id` is signed in to its GitHub account (not just remembering it).
    bool isGitHubSignedIn(const QString &id) const;
    /// Connects profile `id` (not the active one; its token is already in the keychain) to `user`:
    /// its account, name, email and picture.
    void connectGitHub(const QString &id, const core::HostAccount &user);
    /// Signs profile `id` out of GitHub, remembering the account; the active one signs out its session.
    void signOutGitHub(const QString &id);
    /// Forgets profile `id`'s GitHub account; its name and email go back to the typed ones.
    void removeGitHub(const QString &id);

    // ---- GitLabs of a profile that isn't in use (the one in use has them in Connections) ----

    /// Profile `id`'s servers of their own (GitLabs and plain Git servers), in the order they were added.
    QList<core::Host> serversOf(const QString &id) const;
    /// The account profile `id` uses on the GitLab `hostId`; empty for none.
    QString gitLabLoginOf(const QString &id, const QString &hostId) const;
    /// Whether a profile other than `id` uses the account `login` on the GitLab `hostId`.
    bool gitLabLoginUsedByOther(const QString &id, const QString &hostId, const QString &login) const;
    /// Connects profile `id` (not the active one; its token is already in the keychain) to `user` on `host`.
    void connectGitLab(const QString &id, const core::Host &host, const core::HostAccount &user);
    /// Disconnects profile `id` (not the active one) from the GitLab `hostId`: its token leaves the
    /// keychain and its name and email go back to the typed ones if they came from there.
    void removeGitLabFor(const QString &id, const QString &hostId);

    // ---- Pictures ----

    /// "github", "custom" or "none", as AppSettings::pictureSource.
    QString pictureSource() const;
    /// The picture shown for this person now, or a null pixmap for initials.
    QPixmap picture() const { return m_picture; }
    /// The picture of profile `id` for the picker, or a null pixmap for initials.
    QPixmap pictureOf(const QString &id) const;
    /// The picture as the PNG the presence record carries; empty for none.
    QByteArray pictureBytes() const { return m_bytes; }
    /// Profile `id`'s GitHub picture as last seen, or a null pixmap.
    QPixmap gitHubPictureOf(const QString &id) const;
    /// Profile `id`'s picture from the connection under `prefix` ("github", "gitlab/<host>"), as last
    /// seen, or a null pixmap.
    QPixmap connectionPictureOf(const QString &id, const QString &prefix) const;
    /// Where profile `id`'s picture comes from: "custom", "none" or a connection ("github", "gitlab/<host>").
    QString pictureSourceOf(const QString &id) const;
    /// Fetches an account's picture at `avatarUrl` on `host`, cut to the shared square, and gives it to
    /// `done` (a null pixmap when it couldn't be read), while `context` lives.
    void fetchAccountPicture(const core::Host &host, const QString &avatarUrl, QObject *context,
                             std::function<void(const QPixmap &picture)> done) const;
    /// Whether a GitHub picture is there to use.
    bool hasGitHubPicture() const;
    /// The GitHub picture cut to the shared square, or a null pixmap when signed out.
    QPixmap gitHubPicture() const;
    /// The picture of the connection kept under `prefix` ("github", "gitlab/<host>"), cut to the shared
    /// square; a null pixmap when it isn't signed in or has none.
    QPixmap connectionPicture(const QString &prefix) const;

    /// Makes `image` (any picture file) this person's picture, cut to a square. False when it isn't a picture.
    bool useImage(const QString &imagePath);
    void useGitHubPicture();
    void removePicture();
    /// The same three for a profile that isn't active.
    bool useImageFor(const QString &id, const QString &imagePath);
    void setPictureSourceFor(const QString &id, const QString &source);
    /// Makes `picture` (already square, e.g. an account's) profile `id`'s own picture. False when it can't be kept.
    bool usePictureFor(const QString &id, const QPixmap &picture);
    /// Makes the square animated GIF `gif` profile `id`'s own picture (its first frame kept as the still one).
    bool useGifFor(const QString &id, const QByteArray &gif);
    /// Profile `id`'s own picture as the GIF that moves, or empty when it is a still one (or none).
    QByteArray pictureGifOf(const QString &id) const;

    /// The square picture `imagePath` would become, or a null pixmap when it isn't a picture.
    static QPixmap squared(const QString &imagePath);
    /// The picture file at `imagePath`, the right way up; null when it isn't a picture.
    static QImage readImage(const QString &imagePath);
    /// The side of the square picture kept and shared, in pixels.
    static int pictureSide();

    // ---- Sound tag ----

    /// This profile's sound tag (docs/08), the file kept for it in app data; empty for none. It goes
    /// to the team inside the presence record, like the picture.
    QString soundTag() const;
    /// Keeps a copy of `soundPath` (already checked) as this profile's sound tag. False when it can't be copied.
    bool useSound(const QString &soundPath);
    void removeSound();

signals:
    /// The name, email or picture changed; open projects share it with their team.
    void changed();
    /// Another profile became active.
    void activeChanged();
    /// The profile list or a profile's details changed.
    void profilesChanged();
    /// "Switch profile…" was chosen somewhere.
    void pickerRequested();

private:
    Profile(app::AppSettings &settings, Connections &connections, QObject *parent);
    /// The folder kept for profile `id` in app data; with no profiles, the old <app data>/profile.
    QString folderOf(const QString &id) const;
    /// Where a chosen picture is kept.
    QString customPicturePath() const;
    /// Points the settings, the projects list and git's name and email at the active profile.
    void applyActive();
    /// Profiles made before kinds existed become Workspaces: a name, email or picture they took from a
    /// connection is kept as their own, so nothing changes for them.
    void giveKinds();
    /// Where profile `id` keeps the picture of the connection under `prefix`.
    QString connectionPicturePath(const QString &id, const QString &prefix) const;
    /// Fetches the picture at `avatarUrl` and keeps it as profile `id`'s picture from `host`.
    void fetchConnectionPicture(const QString &id, const core::Host &host, const QString &avatarUrl);
    /// Keeps `session`'s picture for the picker, which shows it while that profile isn't active.
    void keepConnectionPicture(const HostSession &session);
    /// Keeps the signed-in GitHub account's name and email for the active profile, and uses them
    /// when that profile takes its identity from GitHub.
    void keepGitHubIdentity();
    /// The same for every GitLab the active profile is connected to; a removed one's go with it.
    void keepGitLabIdentities();
    /// Keeps `session`'s account name and email under its settings key, and uses them when the profile
    /// takes its identity from it; forgets them when the connection was removed.
    void keepIdentityOf(const HostSession &session);
    /// Forgets profile `id`'s name, email and picture from the connection under `prefix`, going back
    /// to the typed ones (and no picture) where they were in use.
    void forgetConnection(const QString &id, const QString &prefix);
    /// `record` with the connection's name and email when its identity comes from one.
    app::ProfileRecord withSourceIdentity(app::ProfileRecord record) const;
    /// Reads the picture for the current source and tells AvatarPictures and the open projects.
    void reload();

    app::AppSettings &m_settings;
    Connections &m_connections;
    HostSession &m_session; ///< the GitHub connection
    app::ProfileStore *m_store = nullptr;
    app::RecentReposStore *m_recentRepos = nullptr;
    QString m_name;
    QString m_email;
    QPixmap m_picture;
    QByteArray m_bytes;
};

} // namespace gitease::ui
