#include "ui/components/AvatarPictures.h"

#include "core/notes/Notes.h"

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QWidget>

namespace gitease::ui {

AvatarPictures &AvatarPictures::instance()
{
    static AvatarPictures pictures;
    return pictures;
}

AvatarPictures::AvatarPictures()
{
    QDirIterator files(folder(), {QStringLiteral("*.png")}, QDir::Files);
    while (files.hasNext()) {
        const QString path = files.next();
        QPixmap picture;
        if (picture.load(path))
            m_byUserId.insert(QFileInfo(path).completeBaseName(), picture);
    }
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
    } else {
        m_byUserId.insert(userId, picture);
        if (keep && QDir().mkpath(folder()))
            picture.save(file, "PNG");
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
        QPixmap picture;
        if (!person.picture.isEmpty() && !picture.loadFromData(person.picture, "PNG"))
            continue;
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
