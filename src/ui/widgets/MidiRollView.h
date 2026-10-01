#pragma once

#include "core/preview/MidiFile.h"

#include <QWidget>

#include <optional>

class QLabel;
class QSlider;

namespace gitease::ui {

class IconButton;
class PianoPlayer;
class SegmentedToggle;

// A MIDI file before and now as two stacked piano rolls: each note a bar over time, one colour per
// track, both on the same time and pitch scale so the change is easy to spot (owner feedback
// 2026-10-01, CV-4). The transport matches the sound viewer's and plays the chosen side as one
// piano (PianoPlayer, Q6).
class MidiRollView final : public QWidget {
    Q_OBJECT
public:
    explicit MidiRollView(QWidget *parent = nullptr);
    ~MidiRollView() override;

    /// Reads the MIDI files on disk; an empty path means that side does not exist.
    void showMidi(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                  const QString &afterLabel);
    /// Stops playing, for when another file is chosen or the view goes away.
    void stop();

protected:
    void hideEvent(QHideEvent *event) override;

private:
    /// One side: its name and its notes, or nothing when it is absent or could not be read.
    struct Side {
        QString label;
        bool present = false;
        std::optional<core::MidiSong> song;
    };
    class Roll;

    /// The side that plays: Now unless only Before exists or Before is chosen.
    int playingSide() const;
    /// Hands the chosen side's song to the player, keeping the playhead where it was.
    void choosePlayingSide();
    void togglePlaying();
    /// Moves the playhead to `fraction` (0 to 1) of the longer song, the roll's time scale.
    void seekToFraction(double fraction);
    void updateTransport();
    /// The roll's time scale in milliseconds: the longer of the two songs.
    qint64 spanMs() const;

    Side m_sides[2];
    Roll *m_roll;
    PianoPlayer *m_player;
    IconButton *m_play;
    IconButton *m_stop;
    QSlider *m_seek;
    QLabel *m_time;
    SegmentedToggle *m_which;
    QSlider *m_volume;
    bool m_seeking = false;
    bool m_pianoMissing = false; ///< the piano could not sound (no bank, or no audio output takes it)
};

} // namespace gitease::ui
