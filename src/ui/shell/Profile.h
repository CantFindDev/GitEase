#pragma once

#include <QByteArray>
#include <QObject>
#include <QPixmap>

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class GitHubSession;

/// This person's profile across every window: their name, email and picture (docs/08). The
/// picture is the one they chose, else their GitHub picture, else none (initials). It goes to the
/// team inside their presence record, so a change here is shared on the next status update.
class Profile final : public QObject {
    Q_OBJECT
public:
    /// The one profile; `install` must have run first.
    static Profile &instance();
    /// Creates the profile from `settings`, following `session` for the GitHub picture.
    static void install(app::AppSettings &settings, GitHubSession &session, QObject *parent);

    QString name() const { return m_name; }
    QString email() const { return m_email; }
    /// Who this person is, as git knows them; read whenever a project opens or the profile is saved.
    void setIdentity(const QString &name, const QString &email);

    /// "github", "custom" or "none", as AppSettings::pictureSource.
    QString pictureSource() const;
    /// The picture shown for this person now, or a null pixmap for initials.
    QPixmap picture() const { return m_picture; }
    /// The picture as the PNG the presence record carries; empty for none.
    QByteArray pictureBytes() const { return m_bytes; }
    /// Whether a GitHub picture is there to use.
    bool hasGitHubPicture() const;
    /// The GitHub picture cut to the shared square, or a null pixmap when signed out.
    QPixmap gitHubPicture() const;

    /// Makes `image` (any picture file) this person's picture, cut to a square. False when it isn't a picture.
    bool useImage(const QString &imagePath);
    void useGitHubPicture();
    void removePicture();

    /// The square picture `imagePath` would become, or a null pixmap when it isn't a picture.
    static QPixmap squared(const QString &imagePath);

signals:
    /// The name, email or picture changed; open projects share it with their team.
    void changed();

private:
    Profile(app::AppSettings &settings, GitHubSession &session, QObject *parent);
    /// Where a chosen picture is kept: <app data>/profile/picture.png.
    static QString customPicturePath();
    /// Reads the picture for the current source and tells AvatarPictures and the open projects.
    void reload();

    app::AppSettings &m_settings;
    GitHubSession &m_session;
    QString m_name;
    QString m_email;
    QPixmap m_picture;
    QByteArray m_bytes;
};

} // namespace gitease::ui
