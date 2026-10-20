#include "core/preview/TimeZoom.h"

#include <algorithm>

namespace gitease::core {

void TimeZoom::zoomTo(qreal zoom, qreal across, qreal maxZoom)
{
    const qreal anchor = fractionAt(across);
    m_zoom = std::clamp(zoom, qreal(1), std::max(qreal(1), maxZoom));
    scrollTo(anchor - across * span());
}

void TimeZoom::scrollTo(qreal start)
{
    m_start = std::clamp(start, qreal(0), std::max(qreal(0), 1 - span()));
}

void TimeZoom::follow(qreal fraction)
{
    if (fitting() || (fraction >= m_start && fraction <= m_start + span()))
        return;
    scrollTo(fraction);
}

} // namespace gitease::core
