#pragma once

#include "core/github/GitHub.h"

#include <QDialog>
#include <QPixmap>

#include <utility>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace gitease::ui {

class HostSession;

/// One profile (docs/08): what it is called (Work, School), the picture the team sees, the name and
/// email its snapshots are saved with, and its connections (GitHub now, others later), each of
/// which can be signed out of or disconnected. The status is not here: it is a state, chosen from
/// the profile menu's Status ▸. Nothing but the
/// connections changes until Save. With an empty `profileId` it makes a new profile.
class ProfileDialog final : public QDialog {
    Q_OBJECT
public:
    ProfileDialog(HostSession &session, const QString &profileId, QWidget *parent = nullptr);

    /// The profile that was made or saved.
    QString profileId() const { return m_id; }

    void accept() override;
    /// Cancelling a new profile also forgets an account connected for it.
    void reject() override;

private:
    /// What happens to the picture on Save.
    enum class PictureChoice { Keep, Image, Connection, None };

    bool isActive() const;
    bool isNew() const { return m_id.isEmpty(); }
    /// Picks a picture file and shows it, without saving it yet.
    void choosePicture();
    /// Shows the picture as it will be after Save, and which picture buttons make sense.
    void updatePicture();
    /// Shows the typed name and email, or the chosen connection's (read-only).
    void showIdentitySource();
    /// Fills "Name and email" with "As typed here" and every connection that can give them.
    void fillIdentitySources();
    /// Lists the connections with Sign in / Sign out / Remove, as they are now.
    void updateConnections();
    /// The profile's GitLabs, each with Sign in / Sign out and Remove, then "Connect GitLab…".
    void addGitLabRows();
    /// The same for a profile that isn't in use: its own GitLabs, signed in to without touching the one in use.
    void addOtherProfileGitLabRows();
    /// Asks, then deletes this profile (never the one in use).
    void confirmDelete();
    /// Forgets the account connected for a profile being made.
    void dropPending();
    /// The name and email `source` gives this profile (the pending account for a new one).
    std::pair<QString, QString> sourceIdentity(const QString &source) const;
    /// Applies the picture choice.
    void applyPicture();
    /// Shows `text` as the reason Save did not go through.
    void showProblem(const QString &text);

    HostSession &m_session;
    QString m_id;
    PictureChoice m_choice = PictureChoice::Keep;
    QString m_choiceSource; ///< with Connection: "github" or "gitlab/<host>"
    QString m_gitLabSource; ///< the GitLab whose picture "Use my GitLab picture" takes, if any
    QString m_imagePath;
    QPixmap m_preview;          ///< the picture after Save; null shows the initials
    QLabel *m_picture;
    QPushButton *m_useGitHub;
    QPushButton *m_useGitLab;
    QPushButton *m_remove;
    QLineEdit *m_label;
    QLineEdit *m_name;
    QLineEdit *m_email;
    QComboBox *m_identityFrom;  ///< "As typed here" or a connection the name and email come from
    QString m_typedName;        ///< the typed name and email, kept while a connection's are shown
    QString m_typedEmail;
    core::HostAccount m_pending; ///< the GitHub account connected for a profile being made
    QLabel *m_heading = nullptr;     ///< the profile's name, big, beside its picture
    QLabel *m_subheading = nullptr;  ///< its name and email under that
    class SettingsCard *m_connectionsCard = nullptr;
    QVBoxLayout *m_connections = nullptr;
    QLabel *m_problem;
    QPushButton *m_save;
};

} // namespace gitease::ui
