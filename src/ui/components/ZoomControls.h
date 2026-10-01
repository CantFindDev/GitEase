#pragma once

#include <QWidget>

class QTimer;
class QToolButton;

namespace gitease::ui {

class IconButton;

// Zoom in, zoom out, fit, then a lens with the zoom in percent that opens Fit / 100% / 200%: the
// buttons for people with a trackpad or a pen and no wheel. The Content Viewer and the All versions
// graph share it so both behave the same (owner feedback 2026-10-01, CV-2).
class ZoomControls final : public QWidget {
    Q_OBJECT
public:
    /// The ui::Shortcuts ids of zoom in, zoom out and fit, named in each button's tooltip.
    ZoomControls(const QString &inShortcut, const QString &outShortcut, const QString &fitShortcut,
                 QWidget *parent = nullptr);

    /// Shows `zoom` (1 = 100%) in the readout; `fitting` checks the Fit button while the view keeps
    /// fitting itself to its space. Cheap to call every frame: the readout keeps one width and
    /// changes its text at most ten times a second.
    void setZoom(qreal zoom, bool fitting);

signals:
    void zoomInRequested();
    void zoomOutRequested();
    void fitRequested();
    /// A size from the readout's menu: 1 for 100%, 2 for 200%.
    void zoomToRequested(qreal zoom);

private:
    IconButton *m_in;
    IconButton *m_out;
    IconButton *m_fit;
    QToolButton *m_readout;
    QTimer *m_settle; ///< shows the latest zoom once the burst of updates pauses
    qreal m_shownZoom = -1;
};

} // namespace gitease::ui
