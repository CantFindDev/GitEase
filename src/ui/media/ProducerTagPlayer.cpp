#include "ui/media/ProducerTagPlayer.h"

#include "core/local/GiteaseFolder.h"

#include <QAudioOutput>
#include <QDir>
#include <QMediaPlayer>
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

QString ProducerTagPlayer::tagFile(const QString &root, const QString &userId)
{
    if (root.isEmpty() || userId.isEmpty())
        return {};
    const QDir folder(QDir(root).filePath(QString(core::kGiteaseFolder) + QStringLiteral("/tags")));
    const QStringList found = folder.entryList({userId + QStringLiteral(".*")}, QDir::Files);
    return found.isEmpty() ? QString() : folder.filePath(found.constFirst());
}

} // namespace gitease::ui
