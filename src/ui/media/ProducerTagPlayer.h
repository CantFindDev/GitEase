#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QAudioOutput;
class QMediaPlayer;

namespace gitease::ui {

/// Plays teammates' producer tags (docs/08) when their work lands: one sound at a time, at most
/// one every kQuietSeconds, so several snapshots arriving together play once.
class ProducerTagPlayer final : public QObject {
    Q_OBJECT
public:
    explicit ProducerTagPlayer(QObject *parent = nullptr);

    static constexpr int kQuietSeconds = 20;

    /// Plays `file` at `volume` (0..100) unless one played less than kQuietSeconds ago.
    void play(const QString &file, int volume);

    /// The tag file of the person with `userId` in the project at `root`, or empty when they have none.
    static QString tagFile(const QString &root, const QString &userId);

private:
    QMediaPlayer *m_player;
    QAudioOutput *m_output;
    QElapsedTimer m_sinceLast;
};

} // namespace gitease::ui
