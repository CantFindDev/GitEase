#pragma once

#include "core/preview/AudioPeaks.h"
#include "core/preview/TimeZoom.h"

#include <QPointer>
#include <QWidget>

class QAudioDecoder;
class QAudioOutput;
class QHBoxLayout;
class QLabel;
class QMediaPlayer;
class QScrollBar;
class QSlider;

namespace gitease::ui {

class IconButton;
class SegmentedToggle;

// Sound files before and now (owner feedback 2026-10-01, CV-4): the two waveforms stacked, one
// transport (play/pause, stop, a seek bar, the time), Before | Now to choose which side plays while
// keeping the playhead, and the volume. Decoding runs in Qt Multimedia's decoder, off this thread;
// the waveform is folded from coarse peaks (core::AudioPeaks) at whatever width it is drawn.
// Zooming along time (wheel, pinch, or the Content Viewer's zoom buttons) shows a stretch of both
// sides with a scroll bar under it, and the view turns the page to keep the playhead in sight.
class AudioCompareView final : public QWidget {
    Q_OBJECT
public:
    explicit AudioCompareView(QWidget *parent = nullptr);
    ~AudioCompareView() override;

    /// Shows the sound files on disk; an empty path means that side does not exist (a new or
    /// deleted file). The labels name the sides ("Before" / "Now", or "Yours" / "Theirs").
    void showAudio(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                   const QString &afterLabel);
    /// Stops playing and decoding, for when another file is chosen or the view goes away.
    void stop();
    /// "0:12" for `ms`; the MIDI viewer's transport shows time the same way.
    static QString clock(qint64 ms);

    /// How many times closer than the whole sound (1 shows all of it), or 0 with nothing shown.
    qreal currentZoom() const;
    /// Zooms to `zoom` around the playhead when it is in view; 0 shows the whole sound.
    void setZoom(qreal zoom);
    /// Puts the Content Viewer's zoom buttons into the transport row.
    void setZoomControls(QWidget *controls);

signals:
    void zoomChanged();

protected:
    void hideEvent(QHideEvent *event) override;

private:
    /// The most peak pairs one side keeps (2 MB): a sound up to six seconds keeps every sample,
    /// a longer one is folded into blocks that still give many per pixel at any sensible width.
    static constexpr int kMaxBlocks = 1 << 18;

    /// One side: its file, what decoding has found so far, and its waveform drawn from that.
    struct Side {
        QString file;
        QString label;
        QPointer<QAudioDecoder> decoder;
        core::PeakBlocks peaks{kMaxBlocks}; ///< evenly spaced peaks, as decoded
        qint64 durationMs = -1;
        int sampleRate = 0;
        int channels = 0;
        bool failed = false;
    };
    class Waves;

    void decode(Side &side);
    /// Zooms by `factor` keeping the point `across` the waveforms (0 to 1) where it is.
    void zoomBy(qreal factor, qreal across);
    /// Moves the zoomed view by `views` of its own width.
    void scrollBy(qreal views);
    /// The closest zoom: a few hundredths of a second across, whatever the length.
    qreal maxZoom() const;
    /// The scroll bar and the waveforms follow a zoom or scroll, and the zoom readout hears of it.
    void viewMoved();
    /// Moves the playhead to `ms`, turning the page of a zoomed view to keep it in sight.
    void showPlayhead(qint64 ms);
    /// The side Before | Now has chosen to play, or the only one there is.
    int playingSide() const;
    void choosePlayingSide(int side);
    void togglePlaying();
    void seekToFraction(double fraction);
    /// Starts dragging the playhead (on the waveforms or the seek bar); playing pauses meanwhile.
    void startScrub();
    /// Moves the dragged playhead and the time to `fraction` (0 to 1) of the playing side,
    /// without seeking yet.
    void scrubTo(double fraction);
    /// Ends the drag: seeks to where the playhead was let go and plays on if it was playing.
    void endScrub();
    /// The playing side's length in milliseconds, from the player once it knows.
    qint64 playingDuration() const;
    void updateTransport();
    /// "WAV, 44100 Hz, Mono, 00:02.351" for one side, once decoding has found its format.
    static QString factsLine(const Side &side);

    Side m_sides[2];
    Waves *m_waves;
    core::TimeZoom m_timeZoom;
    QScrollBar *m_pan;         ///< moves along the zoomed waveforms; hidden while all of it shows
    QHBoxLayout *m_transport;
    QMediaPlayer *m_player;
    QAudioOutput *m_output;
    IconButton *m_play;
    IconButton *m_stop;
    QSlider *m_seek;
    QLabel *m_time;
    SegmentedToggle *m_which;
    QSlider *m_volume;
    qint64 m_scrubMs = -1;        ///< where the dragged playhead is, or -1 while nothing is dragged
    bool m_playAfterScrub = false; ///< the drag paused playing, which goes on when it ends
    QList<float> m_samples; ///< one decoded buffer as floats, reused from buffer to buffer
};

} // namespace gitease::ui
