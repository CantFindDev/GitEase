#pragma once

#include "core/preview/AudioPeaks.h"

#include <QPointer>
#include <QWidget>

class QAudioDecoder;
class QAudioOutput;
class QLabel;
class QMediaPlayer;
class QSlider;

namespace gitease::ui {

class IconButton;
class SegmentedToggle;

// Sound files before and now (owner feedback 2026-10-01, CV-4): the two waveforms stacked, one
// transport (play/pause, stop, a seek bar, the time), Before | Now to choose which side plays while
// keeping the playhead, and the volume. Decoding runs in Qt Multimedia's decoder, off this thread;
// the waveform is folded from coarse peaks (core::AudioPeaks) at whatever width it is drawn.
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
