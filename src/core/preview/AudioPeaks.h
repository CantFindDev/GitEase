#pragma once

#include <QList>
#include <QSpan>

namespace gitease::core {

/// The lowest and highest sample in one column of a waveform, each between -1 and 1.
struct PeakPair {
    float low = 0;
    float high = 0;

    bool operator==(const PeakPair &) const = default;
};

/// Folds interleaved samples (`channels` per frame, each between -1 and 1) into `columns` pairs of
/// the lowest and highest value, all channels together, for drawing a waveform `columns` wide.
/// Columns past the end of a short sound stay at 0. Pure; tested in tst_audiopreview.
QList<PeakPair> peaksFor(QSpan<const float> samples, int channels, int columns);

/// Folds evenly spaced peaks (say one per block of frames) into `columns`, each the lowest and
/// highest of the blocks it covers, for drawing a decoded waveform at any width. Pure.
QList<PeakPair> foldPeaks(QSpan<const PeakPair> blocks, int columns);

/// Accumulates peaks while a decoder hands over buffers, for a sound of `totalFrames` frames.
class PeakBuilder {
public:
    PeakBuilder(qint64 totalFrames, int channels, int columns);

    /// Adds the next interleaved samples, in order.
    void add(QSpan<const float> samples);
    const QList<PeakPair> &peaks() const { return m_peaks; }

private:
    qint64 m_totalFrames;
    int m_channels;
    qint64 m_frame = 0;
    QList<PeakPair> m_peaks;
};

} // namespace gitease::core
