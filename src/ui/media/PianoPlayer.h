#pragma once

#include "core/preview/MidiFile.h"

#include <QObject>

class QAudioSink;
class QTimer;

namespace gitease::ui {

/// Plays a MIDI song as one piano: TinySoundFont with the CC0 piano bank in resources/sounds,
/// streamed to the default audio output while it plays rather than rendered ahead (Q6).
class PianoPlayer final : public QObject {
    Q_OBJECT
public:
    explicit PianoPlayer(QObject *parent = nullptr);
    ~PianoPlayer() override;

    /// Whether the piano can sound: the bank was read and an audio output takes the format.
    /// Loads the bank on first call (about 9 MB), so it is asked when playing, not when showing.
    bool available();
    /// The song to play, from its start; stops what was playing. Does not load the bank.
    void setSong(const core::MidiSong &song);
    void play();
    void pause();
    /// Stops and goes back to the start.
    void stop();
    bool isPlaying() const;
    /// Milliseconds from the song's start.
    qint64 position() const;
    /// The song's length in milliseconds.
    qint64 duration() const;
    void setPosition(qint64 ms);
    /// Linear volume, 0 to 1.
    void setVolume(float volume);
    /// Sounds one key, as if pressed on the piano, until releaseKey; plays over the song if it is
    /// playing. Does nothing when the piano cannot sound.
    void pressKey(int pitch);
    /// Lets a key pressed with pressKey go, so it rings out.
    void releaseKey(int pitch);

signals:
    void positionChanged(qint64 ms);
    void playingChanged(bool playing);

private:
    class Stream;
    class KeyStream;

    /// Called on the GUI thread once the song and its last notes' ring have played out.
    void finish();

    core::MidiSong m_song;
    Stream *m_stream = nullptr;
    QAudioSink *m_sink = nullptr;
    QTimer *m_clock;
    KeyStream *m_keys = nullptr;
    QAudioSink *m_keySink = nullptr;
    /// Stops the keys' audio output a while after the last key went up, so it is not kept busy.
    QTimer *m_keysRest;
    int m_keysDown = 0;
    qint64 m_startMs = 0;  ///< where the sink started, so its processed time maps onto the song
    float m_volume = 0.8f;
    bool m_tried = false;  ///< the bank and output were looked for (once)
    /// Stopped or finished, whatever state the audio output reports: some outputs (macOS) don't
    /// always stop when told, so the playhead and "playing" never rely on it alone.
    bool m_atRest = true;
};

} // namespace gitease::ui
