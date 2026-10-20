#pragma once

#include <QtGlobal>

namespace gitease::core {

/// Which stretch of a sound or song a viewer shows when zoomed in along time. Everything is a
/// fraction of the whole length, so one zoom serves sides of different lengths: 0 is the start, 1
/// the end. A zoom of 1 shows all of it. Pure; tested in tst_audiopreview.
class TimeZoom {
public:
    /// How many times closer than the whole length (1 shows all of it).
    qreal zoom() const { return m_zoom; }
    /// The fraction of the length at the left edge.
    qreal start() const { return m_start; }
    /// The fraction of the length the view shows.
    qreal span() const { return 1 / m_zoom; }
    /// Whether the whole length is in view.
    bool fitting() const { return m_zoom <= 1; }

    /// The fraction of the length at `across` (0 the left edge of the view, 1 the right edge).
    qreal fractionAt(qreal across) const { return m_start + across * span(); }
    /// Where `fraction` of the length is across the view; below 0 or above 1 when out of view.
    qreal acrossAt(qreal fraction) const { return (fraction - m_start) * m_zoom; }

    /// Zooms to `zoom` (at most `maxZoom`, at least 1) keeping the point `across` the view where it is.
    void zoomTo(qreal zoom, qreal across, qreal maxZoom);
    /// Moves the view to start at `start`, kept inside the length.
    void scrollTo(qreal start);
    /// Moves the view by `views` of its own width (negative is back towards the start).
    void scrollBy(qreal views) { scrollTo(m_start + views * span()); }
    /// Turns the page when `fraction` has left the view, so it shows at the left edge again: a
    /// playhead stays in sight while it plays.
    void follow(qreal fraction);

private:
    qreal m_zoom = 1;
    qreal m_start = 0;
};

} // namespace gitease::core
