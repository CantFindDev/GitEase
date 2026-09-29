#pragma once

#include "core/model/Timeline.h"

#include <QGraphicsView>
#include <QHash>
#include <QPainterPath>
#include <QPixmap>

class QGraphicsScene;
class QVariantAnimation;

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

    // Zooms in (factor above 1) or out around the middle of the view, within the allowed range.
    void zoomBy(qreal factor);

    // Brings one version forward: its snapshots and line stay bright, every other version fades
    // back but stays where it is, so the shape of the whole history is still there to read. The
    // view moves to that version's newest snapshot. An empty name shows every version equally.
    void setFocusVersion(const QString &name);
    QString focusVersion() const { return m_focusVersion; }

    // Every version the graph has a line for, left to right, each name once.
    QStringList versionNames() const;
    // The colour a version's line is drawn in.
    QColor versionColor(const QString &name) const;

signals:
    void snapshotChosen(const core::Snapshot &snapshot);
    void keptWorkChosen(const core::PutAsideEntry &entry);
    // A card was double-clicked: the caller decides what that means.
    void snapshotOpened(const core::Snapshot &snapshot);
    // The canvas itself was clicked (not dragged), away from every card: the caller closes
    // whatever it had opened for the chosen card.
    void emptySpaceClicked();

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;

private:
    // Rebuilds every item from the timeline it was last given.
    void rebuild();

    // Where a row's card sits, in scene coordinates.
    QRectF cardRect(int row) const;
    QRectF m_content; // where the drawing itself is, in scene coordinates
    // The middle of a lane's column, in scene coordinates.
    qreal laneCentre(int column) const;

    // Glides the zoom towards `factor` times where it is heading, keeping the scene point under
    // `anchor` (a viewport position) where it is.
    void glideZoom(qreal factor, const QPoint &anchor);
    // Sets the zoom to exactly `zoom`, keeping the scene point under `anchor` still.
    void zoomAround(qreal zoom, const QPointF &anchor);
    // Glides the view so `scenePoint` ends up in the middle.
    void glideTo(const QPointF &scenePoint);
    // How far out the view may zoom: far enough to see the whole graph, however long it is.
    qreal minZoom() const;
    // Whether a lane is pushed back because another version is in focus.
    bool faded(int lane) const;

    // The dot grid behind the cards, drawn only over `rect` and only when the dots would be far
    // enough apart to read as a grid rather than as a grey wash.
    void drawGrid(QPainter *painter, const QRectF &rect) const;

    // Makes the scene bigger than the drawing by a few screens in every direction, so the canvas
    // can be dragged anywhere, like a node-graph editor's, even when the whole graph fits.
    void updateRoam();

    // The row whose card is under a viewport position, or -1.
    int rowAt(const QPoint &viewportPos) const;

    /// A lane by index, or an empty one. By reference: painting asks for lanes once per row per frame.
    const core::TimelineLane &laneAt(int index) const;
    /// Drops everything worked out for drawing, after the timeline or the theme changed.
    void clearDrawingCaches();

    /// A card's title and "who" line already shortened to fit. A card is the same width in scene
    /// units at every zoom, so this is worked out once per row rather than once per frame.
    struct CardText {
        QString title;
        QString who;
        bool ready = false;
    };

    core::Timeline m_timeline;
    QList<CardText> m_cardText;
    QList<QString> m_labelText;    ///< zoomed-out labels, shortened for m_labelRoom pixels
    int m_labelRoom = -1;
    QPainterPath m_cardBody;       ///< a card's outline at the origin, built once per radius
    QPainterPath m_cardBar;        ///< the coloured strip along a card's top, clipped to its corners
    qreal m_cardRadius = -1;
    mutable QPixmap m_gridTile;    ///< one grid cell with its dot, tiled across the canvas
    mutable int m_gridTileSide = 0;
    mutable QRgb m_gridTileColor = 0;
    QGraphicsScene *m_scene;
    QHash<QString, int> m_rowOfSnapshot;
    QString m_selectedId;
    qreal m_zoom = 1.0;
    QPoint m_pressPos;          // where a press on empty canvas started, to tell a click from a drag
    bool m_pressOnEmpty = false;
    bool m_panning = false;     // the middle button is moving the canvas
    QPoint m_panLast;
    QString m_focusVersion;
    QVariantAnimation *m_zoomGlide;   // the zoom easing towards m_zoomTarget
    QVariantAnimation *m_panGlide;    // the view easing towards a point
    qreal m_zoomTarget = 1.0;
    QPointF m_zoomAnchor;
};

} // namespace gitease::ui
