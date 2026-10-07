#include "ui/media/ProducerTagPlayer.h"

#include "core/local/SharedRecords.h"
#include "core/local/GiteaseFolder.h"

#include <QAudioOutput>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QTimer>
#include <QUrl>

namespace gitease::ui {

ProducerTagPlayer::ProducerTagPlayer(QObject *parent)
    : QObject(parent)
    , m_player(new QMediaPlayer(this))
    , m_output(new QAudioOutput(this))
{
    m_player->setAudioOutput(m_output);
}

void ProducerTagPlayer::play(const QString &file, int volume)
{
    if (file.isEmpty() || (m_sinceLast.isValid() && m_sinceLast.elapsed() < kQuietSeconds * 1000))
        return;
    m_sinceLast.start();
    m_output->setVolume(float(std::clamp(volume, 0, 100)) / 100.0f);
    m_player->setSource(QUrl::fromLocalFile(file));
    m_player->play();
}

void ProducerTagPlayer::preview(const QString &file, int volume)
{
    m_player->stop();
    m_output->setVolume(float(std::clamp(volume, 0, 100)) / 100.0f);
    m_player->setSource(QUrl::fromLocalFile(file));
    m_player->play();
}

void ProducerTagPlayer::stop()
{
    m_player->stop();
}

QString ProducerTagPlayer::tagFile(const QList<core::PresenceRecord> &team, const QString &root, const QString &userId)
{
    if (userId.isEmpty())
        return {};
    for (const core::PresenceRecord &person : team) {
        if (person.userId == userId && !person.soundPath.isEmpty() && QFileInfo::exists(person.soundPath))
            return person.soundPath;
    }
    if (root.isEmpty())
        return {};
    const QDir folder(core::SharedRecords::settingsFile(root, QStringLiteral("tags")));
    const QStringList found = folder.entryList({userId + QStringLiteral(".*")}, QDir::Files);
    return found.isEmpty() ? QString() : folder.filePath(found.constFirst());
}

QString ProducerTagPlayer::problemWith(const QString &file)
{
    if (core::Presence::soundFileName(QFileInfo(file).suffix()).isEmpty())
        return QStringLiteral("soundTag.unreadable");
    if (QFileInfo(file).size() > core::Presence::kSoundMaxBytes)
        return QStringLiteral("soundTag.tooBig");
    QMediaPlayer probe;
    QEventLoop wait;
    QTimer::singleShot(4000, &wait, &QEventLoop::quit);
    QObject::connect(&probe, &QMediaPlayer::durationChanged, &wait, [&wait](qint64 duration) {
        if (duration > 0)
            wait.quit();
    });
    QObject::connect(&probe, &QMediaPlayer::errorOccurred, &wait, &QEventLoop::quit);
    probe.setSource(QUrl::fromLocalFile(file));
    wait.exec();
    if (probe.duration() <= 0)
        return QStringLiteral("soundTag.unreadable");
    if (probe.duration() > core::Presence::kSoundMaxMs)
        return QStringLiteral("soundTag.tooLong");
    return {};
}

} // namespace gitease::ui
