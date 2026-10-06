#pragma once

#include "core/github/GitHub.h"
#include "core/host/Host.h"

#include <QDialog>
#include <QHash>
#include <QList>
#include <QPixmap>

#include <utility>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace gitease::ui {

class HostSession;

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
    /// Picks a picture file and shows it, without saving it yet.
    void choosePicture();
    /// Lists the connections the kind allows, with Sign in / Sign out / Remove, as they are now.
    void updateConnections();
    /// The GitHub row: Connect or Sign in again, Sign out, Remove.
    void addGitHubRow();
    /// The GitLab rows, each with its buttons, then "Connect GitLab…" while the kind allows another.
    void addGitLabRows();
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
    /// Asks which GitLab, then signs in to it for this profile.
    void connectGitLab();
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
    bool m_ownImageChanged = false;
    core::HostAccount m_pending; ///< the GitHub account connected for a profile being made
    QList<PendingGitLab> m_pendingGitLabs;
    QHash<QString, QPixmap> m_pendingPictures; ///< pictures of the accounts connected for a profile being made

    QLabel *m_picture;
    QLabel *m_heading = nullptr;    ///< the profile's name, big, beside its picture
    QLabel *m_subheading = nullptr; ///< its name and email under that
    QWidget *m_pictureButtons = nullptr; ///< Choose a picture… / Remove picture (a Workspace's)
    QPushButton *m_removePicture = nullptr;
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
