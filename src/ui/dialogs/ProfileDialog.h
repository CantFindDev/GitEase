#pragma once

#include "core/github/GitHub.h"
#include "core/host/Host.h"

#include <QDialog>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPixmap>

#include <functional>
#include <utility>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace gitease::ui {

class HostSession;
class PictureEditor;

/// One profile (docs/08). Its kind comes first: a GitEase Workspace has its own name, email and
/// picture and connects any number of accounts; a GitHub or GitLab profile is exactly one account
/// there and takes its name, email and picture from it. Also what the profile is called (Work,
/// School), its connections (signed out of or disconnected here) and, for one that exists, deleting
/// it. The status is not here: it is a state, chosen from the profile menu's Status ▸. Nothing but
/// the connections changes until Save. With an empty `profileId` it makes a new profile, whose
/// accounts are signed in to now and given to it when it is made.
class ProfileDialog final : public QDialog {
    Q_OBJECT
public:
    ProfileDialog(HostSession &session, const QString &profileId, QWidget *parent = nullptr);

    /// The profile that was made or saved.
    QString profileId() const { return m_id; }

    void accept() override;
    /// Cancelling a new profile also forgets the accounts connected for it.
    void reject() override;

private:
    /// A GitLab account connected for a profile being made.
    struct PendingGitLab {
        core::Host host;
        core::HostAccount user;
    };

    bool isActive() const;
    bool isNew() const { return m_id.isEmpty(); }
    core::ProfileKind kind() const;
    /// The kind chosen: for a Workspace made from a single account, starts its name, email and
    /// picture from that account's; then shows what the kind has.
    void kindChosen();
    /// Shows what the kind has (typed fields or the account's), the heading and the picture.
    void refresh();
    /// The Profile picture window (upload, adjust, remove) for a Workspace's own picture; kept until Save.
    void editPicture();
    /// Lists the connections the kind allows, with Sign in / Sign out / Remove, as they are now.
    void updateConnections();
    /// The GitHub row: Connect or Sign in again, Sign out, Remove.
    void addGitHubRow();
    /// GitLab (gitlab.com) under GitHub, then each server of its own, then "Connect a server…" while
    /// the kind allows another.
    void addGitLabRows();
    /// One connected server's row, titled `title`, with Sign in / Sign out and Remove; `gitLabCount` is
    /// how many GitLabs the profile has (a GitLab profile keeps one).
    void addServerRow(const core::Host &host, const QString &title, qsizetype gitLabCount);
    /// A row offering to connect something, with one button.
    void addConnectRow(const QString &title, const QString &hint, const QString &buttonKey, const QString &buttonHintKey, const QString &icon,
                       std::function<void()> onClick);
    /// Asks, then deletes this profile (never the one in use).
    void confirmDelete();

    /// The GitLabs this profile has: connected for it now (new), in use, or kept for it.
    QList<core::Host> gitLabsHeld() const;
    /// The GitHub account this profile has, signed in or remembered; empty for none.
    QString gitHubLogin(bool *signedIn = nullptr) const;
    /// This profile's account on the GitLab `host`, signed in or remembered; empty for none.
    QString gitLabLogin(const core::Host &host, bool *signedIn = nullptr) const;
    /// The one connection a GitHub or GitLab profile takes everything from ("github", "gitlab/<host>");
    /// empty for a Workspace or while that account isn't connected yet.
    QString singleSource() const;
    /// The name and email `source` gives this profile (the pending account for a new one).
    std::pair<QString, QString> sourceIdentity(const QString &source) const;
    /// The picture `source` gives this profile; null when there is none (yet).
    QPixmap sourcePicture(const QString &source) const;
    /// Fetches the picture of an account connected for a profile being made.
    void fetchPendingPicture(const core::Host &host, const core::HostAccount &user, const QString &source);

    /// Signs in to GitHub for this profile (the session in use, or one kept for this profile only).
    void connectGitHub();
    /// Asks which server of its own (ConnectServerDialog), then signs in to it for this profile.
    void connectServer();
    /// Signs in to `host` for this profile and adds it (the profile in use, or kept for this one).
    void connectHost(const core::Host &host);
    /// Takes the connection under `source` off this profile (a pending one is forgotten).
    void removeConnection(const QString &source);
    /// Forgets the GitHub account connected for a profile being made.
    void dropPending();
    /// Forgets the GitLab account connected for a profile being made on host `hostId` (every one when empty).
    void dropPendingGitLab(const QString &hostId);

    /// Saves the picture for the kind: the account's (`single`), or the Workspace's own (chosen, kept or none).
    void applyPicture(const QString &single);
    /// Shows `text` as the reason Save did not go through.
    void showProblem(const QString &text);

    HostSession &m_session;
    QString m_id;
    core::ProfileKind m_savedKind = core::ProfileKind::Workspace;
    QString m_savedPictureSource; ///< where the picture came from when the window opened
    QPixmap m_ownImage;           ///< the Workspace's own picture: kept, chosen now, or taken from its account
    QImage m_ownOriginal;         ///< the whole picture file chosen in this window, for adjusting the crop
    QByteArray m_ownGif;          ///< the Workspace's own picture as the GIF that moves; empty for a still one
    bool m_ownImageChanged = false;
    core::HostAccount m_pending; ///< the GitHub account connected for a profile being made
    QList<PendingGitLab> m_pendingGitLabs;
    QHash<QString, QPixmap> m_pendingPictures; ///< pictures of the accounts connected for a profile being made

    PictureEditor *m_picture; ///< the picture; hovering it changes or removes a Workspace's
    QLabel *m_heading = nullptr;    ///< the profile's name, big, beside its picture
    QLabel *m_subheading = nullptr; ///< its name and email under that
    QComboBox *m_kind;
    QLineEdit *m_label;
    QLineEdit *m_name;
    QLineEdit *m_email;
    QWidget *m_nameRow = nullptr;   ///< Name and Email: a Workspace's own
    QWidget *m_emailRow = nullptr;
    QWidget *m_fromAccountRow = nullptr; ///< "Name, email and picture: from your account" for the others
    QLabel *m_fromAccount = nullptr;
    QLabel *m_connectionsTitle = nullptr;
    class SettingsCard *m_connectionsCard = nullptr;
    QVBoxLayout *m_connections = nullptr;
    QLabel *m_problem;
    QPushButton *m_save = nullptr;
};

} // namespace gitease::ui
