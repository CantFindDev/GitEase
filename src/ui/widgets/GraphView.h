#pragma once

#include "core/model/Timeline.h"

#include <QGraphicsView>
#include <QHash>

class QGraphicsScene;

namespace gitease::ui {

// The version graph on a canvas you can move around: every version is a column, every snapshot a
// card carrying its title, and the lines between them show where a version began and where its
// work was brought in (docs/07).
//
// The lane maths is not here: `core/history/TimelineLayout` works out the columns, the arrows and
// which colour each version gets, and this only draws the answer.
class GraphView final : public QGraphicsView {
    Q_OBJECT
public:
    explicit GraphView(QWidget *parent = nullptr);

    // Replaces everything on the canvas. Keeps the view where it was when `timeline` describes the
    // same snapshots as before, so a refresh doesn't throw away where the person had scrolled to.
    void setTimeline(const core::Timeline &timeline);

    // Puts the card for `snapshotId` in view and marks it as chosen. An unknown id clears the choice.
    void selectSnapshot(const QString &snapshotId);
    QString selectedSnapshotId() const { return m_selectedId; }

    // Scales the canvas so the whole graph fits, up to normal size.
    void fitGraph();

signals:
    void snapshotChosen(const core::Snapshot &snapshot);
    void keptWorkChosen(const core::PutAsideEntry &entry);
    // A card was double-clicked: the caller decides what that means.
    void snapshotOpened(const core::Snapshot &snapshot);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;

private:
    // Rebuilds every item from the timeline it was last given.
    void rebuild();

    // Where a row's card sits, in scene coordinates.
    QRectF cardRect(int row) const;
    // The middle of a lane's column, in scene coordinates.
    qreal laneCentre(int column) const;

    void applyZoom(qreal factor);

    core::Timeline m_timeline;
    QGraphicsScene *m_scene;
    QHash<QString, int> m_rowOfSnapshot;
    QString m_selectedId;
    qreal m_zoom = 1.0;
};

} // namespace gitease::ui
