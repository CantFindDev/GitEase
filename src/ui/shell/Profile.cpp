#include "ui/shell/Profile.h"

#include "app/settings/AppSettings.h"
#include "core/model/Presence.h"
#include "core/notes/Notes.h"
#include "ui/components/AvatarPictures.h"
#include "ui/online/GitHubSession.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QStandardPaths>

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

void Profile::install(app::AppSettings &settings, GitHubSession &session, QObject *parent)
{
    if (!g_profile)
        g_profile = new Profile(settings, session, parent);
}

Profile::Profile(app::AppSettings &settings, GitHubSession &session, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_session(session)
{
    connect(&m_session, &GitHubSession::changed, this, [this] {
        if (pictureSource() == QLatin1String("github"))
            reload();
    });
    reload();
}

QString Profile::customPicturePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("profile/picture.png"));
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
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    return image.isNull() ? QPixmap() : QPixmap::fromImage(centreSquare(image));
}

bool Profile::useImage(const QString &imagePath)
{
    const QPixmap picture = squared(imagePath);
    if (picture.isNull() || !QDir().mkpath(QFileInfo(customPicturePath()).absolutePath()) || !picture.save(customPicturePath(), "PNG"))
        return false;
    m_settings.setPictureSource(QStringLiteral("custom"));
    reload();
    return true;
}

void Profile::useGitHubPicture()
{
    m_settings.setPictureSource(QStringLiteral("github"));
    reload();
}

void Profile::removePicture()
{
    m_settings.setPictureSource(QStringLiteral("none"));
    reload();
}

void Profile::reload()
{
    const QString source = pictureSource();
    QPixmap picture;
    if (source == QLatin1String("custom"))
        picture.load(customPicturePath());
    else if (source == QLatin1String("github"))
        picture = gitHubPicture();
    m_picture = picture;
    m_bytes = pngOf(picture);
    if (!m_email.isEmpty())
        AvatarPictures::instance().set(core::noteUserId(m_email), m_picture, false);
    emit changed();
}

} // namespace gitease::ui
