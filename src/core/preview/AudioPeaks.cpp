#include "core/preview/AudioPeaks.h"

#include <algorithm>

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
    if (columns <= 0 || blocks.empty())
        return {};
    QList<PeakPair> folded(columns);
    const qsizetype count = qsizetype(blocks.size());
    for (int column = 0; column < columns; ++column) {
        const qsizetype first = qsizetype(qint64(column) * count / columns);
        const qsizetype last = std::max(first + 1, qsizetype(qint64(column + 1) * count / columns));
        PeakPair &peak = folded[column];
        for (qsizetype i = first; i < last && i < count; ++i) {
            peak.low = std::min(peak.low, blocks[i].low);
            peak.high = std::max(peak.high, blocks[i].high);
        }
    }
    return folded;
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
