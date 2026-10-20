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
/// highest of the blocks it covers, for drawing a decoded waveform at any width. When there are more
/// columns than blocks (a short sound drawn wide) the peaks are blended between neighbouring blocks,
/// so the outline slopes instead of stepping. Pure.
QList<PeakPair> foldPeaks(QSpan<const PeakPair> blocks, int columns);
/// The same for the stretch from block position `from` to `to` (fractions allowed), for a waveform
/// zoomed in along time; columns past the last block stay at 0. Pure.
QList<PeakPair> foldPeaks(QSpan<const PeakPair> blocks, int columns, double from, double to);

/// Cuts interleaved samples into peaks of equal blocks of frames while a decoder hands over buffers
/// of any length: a block cut short by the end of a buffer is finished by the next one, so no block
/// covers less sound than the others (which would draw as a dip). Blocks start one frame long, so a
/// short sound keeps every sample; each time there are `maxBlocks` of them, neighbouring pairs merge
/// and blocks become twice as long, so a long sound never holds more than `maxBlocks` pairs.
class PeakBlocks {
public:
    explicit PeakBlocks(int maxBlocks);

    /// Adds the next interleaved samples, `channels` per frame, in order.
    void add(QSpan<const float> samples, int channels);
    /// Keeps the last, shorter block once the sound has ended.
    void finish();
    const QList<PeakPair> &blocks() const { return m_blocks; }
    /// How many frames one block covers now.
    qint64 blockFrames() const { return m_blockFrames; }
    /// How many frames were added in all.
    qint64 frames() const { return m_frames; }

private:
    /// Merges neighbouring blocks, halving their number and doubling their length.
    void halve();

    qsizetype m_maxBlocks;
    qint64 m_blockFrames = 1;
    qint64 m_filled = 0;
    qint64 m_frames = 0;
    PeakPair m_current;
    QList<PeakPair> m_blocks;
};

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
