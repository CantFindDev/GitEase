#include "core/preview/AudioPeaks.h"

#include <algorithm>
#include <cmath>

namespace gitease::core {

QList<PeakPair> peaksFor(QSpan<const float> samples, int channels, int columns)
{
    if (channels <= 0 || columns <= 0)
        return {};
    PeakBuilder builder(qint64(samples.size()) / channels, channels, columns);
    builder.add(samples);
    return builder.peaks();
}

QList<PeakPair> foldPeaks(QSpan<const PeakPair> blocks, int columns)
{
    return foldPeaks(blocks, columns, 0, double(blocks.size()));
}

QList<PeakPair> foldPeaks(QSpan<const PeakPair> blocks, int columns, double from, double to)
{
    if (columns <= 0 || blocks.empty() || !(to > from))
        return {};
    QList<PeakPair> folded(columns);
    const qsizetype count = qsizetype(blocks.size());
    const double perColumn = (to - from) / columns;
    if (perColumn < 1) {
        for (int column = 0; column < columns; ++column) {
            const double centre = from + (column + 0.5) * perColumn;
            if (centre < 0 || centre >= double(count))
                continue;
            const double at = std::clamp(centre - 0.5, 0.0, double(count - 1));
            const qsizetype first = qsizetype(at);
            const qsizetype next = std::min(first + 1, count - 1);
            const float part = float(at - double(first));
            folded[column] = {blocks[first].low + (blocks[next].low - blocks[first].low) * part,
                              blocks[first].high + (blocks[next].high - blocks[first].high) * part};
        }
        return folded;
    }
    for (int column = 0; column < columns; ++column) {
        const qsizetype first = std::max<qsizetype>(0, qsizetype(std::floor(from + column * (to - from) / columns)));
        const qsizetype last = std::max(first + 1, qsizetype(std::floor(from + (column + 1) * (to - from) / columns)));
        PeakPair &peak = folded[column];
        for (qsizetype i = first; i < last && i < count; ++i) {
            peak.low = std::min(peak.low, blocks[i].low);
            peak.high = std::max(peak.high, blocks[i].high);
        }
    }
    return folded;
}

PeakBlocks::PeakBlocks(int maxBlocks)
    : m_maxBlocks(std::max(2, maxBlocks & ~1))
{
}

void PeakBlocks::add(QSpan<const float> samples, int channels)
{
    if (channels <= 0)
        return;
    for (qsizetype i = 0; i + channels <= samples.size(); i += channels) {
        for (int c = 0; c < channels; ++c) {
            const float value = std::clamp(samples[i + c], -1.0f, 1.0f);
            m_current.low = std::min(m_current.low, value);
            m_current.high = std::max(m_current.high, value);
        }
        ++m_frames;
        if (++m_filled == m_blockFrames) {
            m_blocks.append(m_current);
            m_current = {};
            m_filled = 0;
            if (m_blocks.size() == m_maxBlocks)
                halve();
        }
    }
}

void PeakBlocks::halve()
{
    const qsizetype half = m_blocks.size() / 2;
    for (qsizetype i = 0; i < half; ++i) {
        const PeakPair &a = m_blocks.at(2 * i);
        const PeakPair &b = m_blocks.at(2 * i + 1);
        m_blocks[i] = {std::min(a.low, b.low), std::max(a.high, b.high)};
    }
    m_blocks.resize(half);
    m_blockFrames *= 2;
}

void PeakBlocks::finish()
{
    if (m_filled > 0)
        m_blocks.append(m_current);
    m_current = {};
    m_filled = 0;
}

PeakBuilder::PeakBuilder(qint64 totalFrames, int channels, int columns)
    : m_totalFrames(std::max<qint64>(1, totalFrames))
    , m_channels(std::max(1, channels))
    , m_peaks(std::max(0, columns))
{
}

void PeakBuilder::add(QSpan<const float> samples)
{
    if (m_peaks.isEmpty())
        return;
    const qsizetype columns = m_peaks.size();
    for (qsizetype i = 0; i + m_channels <= samples.size(); i += m_channels, ++m_frame) {
        const qsizetype column = std::min<qsizetype>(columns - 1, qsizetype(m_frame * columns / m_totalFrames));
        PeakPair &peak = m_peaks[column];
        for (int c = 0; c < m_channels; ++c) {
            const float value = std::clamp(samples[i + c], -1.0f, 1.0f);
            peak.low = std::min(peak.low, value);
            peak.high = std::max(peak.high, value);
        }
    }
}

} // namespace gitease::core
