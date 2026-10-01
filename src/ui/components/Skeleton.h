#pragma once

#include <QWidget>

class QAbstractScrollArea;
class QTimer;

namespace gitease::ui {

/// The colour a skeleton shape is drawn in now: the panel colour, breathing slowly while motion is
/// allowed and still otherwise (docs/ui/08 §7).
QColor skeletonColor();

/// Draws one skeleton shape, rounded like the real content it stands for.
void paintSkeleton(QPainter &painter, const QRectF &rect, qreal radius);

// The shape of what is coming while it loads, instead of a spinner (owner feedback 2026-10-01,
// LP-1): rows of a file list, or a picture with its details. Shown only after a short wait, so a
// fast load never flashes; not focusable; says once that it is loading for screen readers.
class Skeleton final : public QWidget {
    Q_OBJECT
public:
    enum class Shape { FileRows, Preview };

    /// A skeleton of `shape`. FileRows lies over `list`'s viewport and follows its size; Preview
    /// is placed in a layout like any widget.
    Skeleton(Shape shape, QWidget *parent, QAbstractScrollArea *list = nullptr);

    /// Shows the skeleton if loading takes longer than the short wait; `what` is said once.
    void start(const QString &what);
    /// Hides it; the real content takes its place.
    void stop();
    bool isLoading() const { return m_loading; }

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Shape m_shape;
    QAbstractScrollArea *m_list;
    QTimer *m_delay;
    QTimer *m_breath;
    bool m_loading = false;
};

} // namespace gitease::ui
