#pragma once

#include "core/preview/MidiFile.h"
#include "core/preview/TimeZoom.h"

#include <QWidget>

#include <optional>

class QHBoxLayout;
class QLabel;
class QScrollBar;
class QSlider;

namespace gitease::ui {

class IconButton;
class PianoPlayer;
class SegmentedToggle;

// A MIDI file before and now as two stacked piano rolls shaped like a music program's: a piano
// down the left (press a key to hear it), bars along the top, each note a named bar in its track's
// colour, both sides on the same time and pitch scale so the change is easy to spot (owner feedback
// 2026-10-01, CV-4; reshaped 2026-10-20). The transport matches the
// sound viewer's and plays the chosen side as one piano (PianoPlayer, Q6). Ctrl and the wheel, a
// pinch or the Content Viewer's zoom buttons zoom along time like the sound viewer.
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

    /// How many times closer than the whole song (1 shows all of it), or 0 with nothing shown.
    qreal currentZoom() const;
    /// Zooms to `zoom` around the playhead when it is in view; 0 shows the whole song.
    void setZoom(qreal zoom);
    /// Puts the Content Viewer's zoom buttons into the transport row.
    void setZoomControls(QWidget *controls);

signals:
    void zoomChanged();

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
    /// Sounds `key` on the piano for a key of the roll held down; false, and the transport says
    /// so, when the piano cannot sound.
    bool pressKey(int key);
    /// Starts dragging the playhead (on the notes, the ruler or the seek bar); playing pauses meanwhile.
    void startScrub();
    /// Moves the dragged playhead and the time to `fraction` (0 to 1) of the roll, without seeking yet.
    void scrubTo(double fraction);
    /// Ends the drag: seeks to where the playhead was let go and plays on if it was playing.
    void endScrub();
    /// Moves the playhead to `fraction` (0 to 1) of the longer song, the roll's time scale.
    void seekToFraction(double fraction);
    void updateTransport();
    /// The roll's time scale in milliseconds: the longer of the two songs.
    qint64 spanMs() const;
    /// Zooms by `factor` keeping the point `across` the notes (0 to 1) where it is.
    void zoomBy(qreal factor, qreal across);
    /// Moves the zoomed view by `views` of its own width.
    void scrollBy(qreal views);
    /// The closest zoom: half a second across, whatever the length.
    qreal maxZoom() const;
    /// The scroll bar and the roll follow a zoom or scroll, and the zoom readout hears of it.
    void viewMoved();
    /// Moves the playhead to `ms`, turning the page of a zoomed view to keep it in sight.
    void showPlayhead(qint64 ms);

    Side m_sides[2];
    Roll *m_roll;
    core::TimeZoom m_timeZoom;
    QScrollBar *m_pan;         ///< moves along the zoomed roll; hidden while all of it shows
    QHBoxLayout *m_transport;
    PianoPlayer *m_player;
    IconButton *m_play;
    IconButton *m_stop;
    QSlider *m_seek;
    QLabel *m_time;
    SegmentedToggle *m_which;
    QSlider *m_volume;
    qint64 m_scrubMs = -1;        ///< where the dragged playhead is, or -1 while nothing is dragged
    bool m_playAfterScrub = false; ///< the drag paused playing, which goes on when it ends
    bool m_pianoMissing = false; ///< the piano could not sound (no bank, or no audio output takes it)
};

} // namespace gitease::ui
