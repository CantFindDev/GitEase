#include "ui/components/AvatarPictures.h"

#include "core/notes/Notes.h"
#include "ui/media/GifEncoder.h"

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QTimer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QWidget>

#include <algorithm>
#include <utility>

namespace gitease::ui {

AvatarPictures &AvatarPictures::instance()
{
    static AvatarPictures pictures;
    return pictures;
}

namespace {

/// How often moving pictures are looked at: often enough for smooth GIFs, rarely enough to stay light.
constexpr int kFrameMs = 40;

} // namespace

AvatarPictures::AvatarPictures()
    : m_clock(new QTimer(this))
{
    m_started.start();
    m_clock->setInterval(kFrameMs);
    connect(m_clock, &QTimer::timeout, this, &AvatarPictures::tick);
    QDirIterator files(folder(), {QStringLiteral("*.png"), QStringLiteral("*.gif")}, QDir::Files);
    while (files.hasNext()) {
        const QString path = files.next();
        QFile file(path);
        const QPixmap picture = file.open(QIODevice::ReadOnly) ? fromBytes(file.readAll()) : QPixmap();
        if (!picture.isNull())
            m_byUserId.insert(QFileInfo(path).completeBaseName(), picture);
    }
}

QPixmap AvatarPictures::fromBytes(const QByteArray &bytes)
{
    if (bytes.isEmpty())
        return {};
    const size_t key = qHash(bytes);
    if (const auto known = m_firstFrameByBytes.constFind(key); known != m_firstFrameByBytes.cend())
        return *known;
    QPixmap first;
    if (GifEncoder::isGif(bytes)) {
        const QList<GifEncoder::Frame> frames = GifEncoder::read(bytes);
        if (frames.isEmpty())
            return {};
        first = QPixmap::fromImage(frames.first().image);
        if (frames.size() > 1) {
            Animation animation;
            int end = 0;
            for (const GifEncoder::Frame &frame : frames) {
                animation.frames.append(animation.frames.isEmpty() ? first : QPixmap::fromImage(frame.image));
                end += frame.delayMs;
                animation.ends.append(end);
            }
            m_animations.insert(first.cacheKey(), animation);
        }
    } else if (!first.loadFromData(bytes)) {
        return {};
    }
    m_firstFrameByBytes.insert(key, first);
    return first;
}

QPixmap AvatarPictures::frameFor(const QPixmap &picture, QPainter &painter, const QRectF &rect)
{
    const auto animation = m_animations.constFind(picture.cacheKey());
    if (animation == m_animations.cend() || animation->ends.isEmpty())
        return picture;
    // Drawn on a widget: it is repainted there for the next frame (a picture painted into an image stays still).
    if (auto *widget = dynamic_cast<QWidget *>(painter.device())) {
        m_shown.append({widget, painter.transform().mapRect(rect).toAlignedRect().adjusted(-1, -1, 1, 1)});
        if (!m_clock->isActive())
            m_clock->start();
    }
    const qint64 at = m_started.elapsed() % animation->ends.last();
    const auto frame = std::upper_bound(animation->ends.cbegin(), animation->ends.cend(), int(at));
    return animation->frames.value(int(frame - animation->ends.cbegin()), picture);
}

void AvatarPictures::tick()
{
    // Each place asks again when it repaints, so places no longer showing one drop out by themselves.
    const QList<std::pair<QPointer<QWidget>, QRect>> shown = std::exchange(m_shown, {});
    for (const auto &[widget, rect] : shown) {
        if (widget && widget->isVisible())
            widget->update(rect);
    }
    if (shown.isEmpty())
        m_clock->stop();
}

QString AvatarPictures::folder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("people"));
}

QPixmap AvatarPictures::forEmail(const QString &email) const
{
    if (email.isEmpty() || m_byUserId.isEmpty())
        return {};
    auto known = m_userIdByEmail.constFind(email);
    if (known == m_userIdByEmail.cend())
        known = m_userIdByEmail.insert(email, core::noteUserId(email));
    return m_byUserId.value(*known);
}

void AvatarPictures::set(const QString &userId, const QPixmap &picture, bool keep)
{
    if (userId.isEmpty())
        return;
    const QString file = QDir(folder()).filePath(userId + QStringLiteral(".png"));
    if (picture.isNull()) {
        if (!m_byUserId.remove(userId))
            return;
        QFile::remove(file);
        QFile::remove(QDir(folder()).filePath(userId + QStringLiteral(".gif")));
    } else {
        m_byUserId.insert(userId, picture);
        if (keep && QDir().mkpath(folder())) {
            picture.save(file, "PNG");
            QFile::remove(QDir(folder()).filePath(userId + QStringLiteral(".gif"))); // a still one replaces a moving one
        }
    }
    announce();
}

void AvatarPictures::takeFrom(const QList<core::PresenceRecord> &team)
{
    for (const core::PresenceRecord &person : team) {
        if (person.userId.isEmpty())
            continue;
        const auto seen = m_bytesByUserId.constFind(person.userId);
        if (seen != m_bytesByUserId.cend() && *seen == person.picture)
            continue;
        m_bytesByUserId.insert(person.userId, person.picture);
        const QPixmap picture = fromBytes(person.picture);
        if (!person.picture.isEmpty() && picture.isNull())
            continue;
        if (GifEncoder::isGif(person.picture) && !picture.isNull()) {
            // A moving picture is kept as the GIF itself, so it still moves next launch.
            m_byUserId.insert(person.userId, picture);
            QFile::remove(QDir(folder()).filePath(person.userId + QStringLiteral(".png")));
            QSaveFile file(QDir(folder()).filePath(person.userId + QStringLiteral(".gif")));
            if (QDir().mkpath(folder()) && file.open(QIODevice::WriteOnly)) {
                file.write(person.picture);
                file.commit();
            }
            announce();
            continue;
        }
        set(person.userId, picture, true);
    }
}

void AvatarPictures::announce()
{
    emit changed();
    for (QWidget *window : QApplication::topLevelWidgets())
        window->update();
}

} // namespace gitease::ui
