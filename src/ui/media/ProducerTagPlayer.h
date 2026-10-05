#pragma once

#include "core/model/Presence.h"

#include <QElapsedTimer>
#include <QList>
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

    /// Plays `file` now, whatever played last: someone listening to their own sound.
    void preview(const QString &file, int volume);
    void stop();

    /// The sound tag of the person with `userId`: the one their status record carries, else the one
    /// saved in the project at `root` before sounds went with the profile; empty when they have none.
    static QString tagFile(const QList<core::PresenceRecord> &team, const QString &root, const QString &userId);

    /// Why `file` can't be a sound tag, as a wording key ("soundTag.tooLong"); empty when it can.
    /// Waits up to a few seconds while the sound is opened.
    static QString problemWith(const QString &file);

private:
    QMediaPlayer *m_player;
    QAudioOutput *m_output;
    QElapsedTimer m_sinceLast;
};

} // namespace gitease::ui
