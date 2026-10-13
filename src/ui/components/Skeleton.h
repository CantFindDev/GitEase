#pragma once

#include <QWidget>

class QAbstractScrollArea;
class QListView;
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
    enum class Shape {
        FileRows, ///< rows of a file list, over a list
        Preview,  ///< a picture with its details, placed in a layout
        Snapshots, ///< people with their snapshot cards under them, covering what was there (the rail, History)
        Graph,    ///< a column of snapshot cards on the canvas, covering it (All versions)
        Details,  ///< a snapshot's title, details, buttons and file rows, covering the details pane
        FileTiles, ///< cards of a file grid, over an icon-mode list
        Activity, ///< two chart cards over rows of people, covering the Activity section
    };

    /// A skeleton of `shape`. FileRows lies over `list`'s viewport and follows its size; Preview
    /// is placed in a layout like any widget.
    Skeleton(Shape shape, QWidget *parent, QAbstractScrollArea *list = nullptr);
    /// A Snapshots, Graph, Details or Activity skeleton that covers `cover` completely and follows its size.
    static Skeleton *covering(Shape shape, QWidget *cover);

    /// Also covers `grid` (the same files as cards) with tiles, started and stopped with this one.
    void alsoOver(QListView *grid);

    /// Shows the skeleton if loading takes longer than the short wait; `what` is said once.
    void start(const QString &what);
    /// Hides it; the real content takes its place.
    void stop();
    bool isLoading() const { return m_loading; }

protected:
    void paintEvent(QPaintEvent *event) override;
    /// The Snapshots and Graph shapes, on the covered widget's own background.
    void paintCards(QPainter &painter);
    /// The Details shape, on the covered widget's own background.
    void paintDetails(QPainter &painter);
    /// The Activity shape, on the covered widget's own background.
    void paintActivity(QPainter &painter);
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Shape m_shape;
    QAbstractScrollArea *m_list;
    QWidget *m_follow = nullptr; ///< the widget whose whole area this covers
    QTimer *m_delay;
    QTimer *m_breath;
    Skeleton *m_twin = nullptr; ///< the grid's tiles, kept in step with these rows
    bool m_loading = false;
};

} // namespace gitease::ui
