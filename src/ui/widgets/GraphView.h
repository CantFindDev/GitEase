#pragma once

#include "core/model/SnapshotTags.h"
#include "core/model/Timeline.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPainterPath>
#include <QPixmap>
#include <QWidget>

#include <functional>

class QTimer;

namespace gitease::ui {

/// A value that eases towards a target over a fixed time and can be given a new target mid-way
/// without a jump in position or speed. Time-based, so every frame rate draws the same path.
class Glide {
public:
    /// Where the value is at `now` (milliseconds on the canvas's clock).
    double valueAt(qint64 now) const;
    /// Heads for `to`, arriving `durationMs` after `now`; 0 ms jumps there.
    void retarget(double to, qint64 now, int durationMs);
    /// Puts the value at `to` at once and stops.
    void jump(double to);
    /// True while the value is still on its way at `now`.
    bool moving(qint64 now) const;
    double target() const { return m_to; }

private:
    /// Speed at `now`, in units per millisecond.
    double velocityAt(qint64 now) const;

    double m_from = 0;
    double m_to = 0;
    double m_startSpeed = 0; ///< units per millisecond when the glide began
    qint64 m_start = 0;
    int m_duration = 0;      ///< 0 means settled at m_to
};

/// The version graph on a canvas that pans and zooms: a column per version, a card per snapshot, and
/// lines for where a version began and where its work was brought in (docs/07). The lane maths lives
/// in `core/history/TimelineLayout`; this widget keeps its own fractional zoom and position and paints
/// only the rows inside the visible rectangle.
class GraphView final : public QWidget {
    Q_OBJECT
public:
    /// Milliseconds since some fixed moment. The canvas moves by this clock, never by frame counts.
    using Clock = std::function<qint64()>;

    explicit GraphView(QWidget *parent = nullptr);

    /// Replaces everything on the canvas. The view stays where it was when `timeline` has the same
    /// shape as before, so a refresh does not move the person somewhere else.
    void setTimeline(const core::Timeline &timeline);
    /// The tags each snapshot carries and the project's tags to draw them with; cards show them under their title.
    void setTags(QHash<QString, QStringList> sets, QList<core::TagDefinition> definitions);
    /// The project's conventions changed (a word, or its colour): cards draw their titles again.
    void conventionsChanged();

    /// Marks the card for `snapshotId` as chosen and glides it into view. An unknown id clears it.
    void selectSnapshot(const QString &snapshotId);
    QString selectedSnapshotId() const { return m_selectedId; }

    /// Glides to show the top of the history across the whole width, never enlarged past 100 %.
    void fitGraph();

    /// Zooms by `factor` around the middle of the view, eased, within the allowed range.
    void zoomBy(qreal factor);
    /// Zooms by `factor` keeping the canvas point under `viewPos` still, eased. Repeated calls move
    /// the target of the zoom already under way rather than starting a new one.
    void zoomAt(qreal factor, const QPointF &viewPos);

    /// Brings one version forward and fades every other one back; the view glides to that version's
    /// newest snapshot. An empty name shows every version equally.
    void setFocusVersion(const QString &name);
    QString focusVersion() const { return m_focusVersion; }

    /// Every version the graph has a line for, left to right, each name once.
    QStringList versionNames() const;
    /// The colour a version's line is drawn in.
    QColor versionColor(const QString &name) const;

    /// The drawing's extent in canvas units.
    QRectF contentRect() const { return m_content; }
    /// Puts `canvasPoint` in the middle of the view at once, stopping any movement.
    void centreOn(const QPointF &canvasPoint);
    /// The canvas point under a view position, as the view stands right now.
    QPointF canvasAt(const QPointF &viewPos) const;
    /// The current zoom (1 = cards at their natural size).
    qreal zoom() const { return m_zoom; }
    /// True while a zoom, a glide, a fling or a fade is still under way.
    bool isMoving() const;

    /// A rectangle of the view that something opaque on top hides (the floating details panel);
    /// frames skip repainting it. Empty when nothing covers the canvas.
    void setCoveredRect(const QRect &viewRect);

    /// Replaces the clock; measurements use it to step frames at an exact rate.
    void setClock(Clock clock);
    /// Moves every animation to the clock's current time and repaints. The frame timer calls this
    /// once per display refresh; a measurement may call it directly.
    void advanceFrame();

signals:
    void snapshotChosen(const core::Snapshot &snapshot);
    void keptWorkChosen(const core::PutAsideEntry &entry);
    /// A card was double-clicked; the caller decides what that means.
    void snapshotOpened(const core::Snapshot &snapshot);
    /// The canvas was clicked (not dragged) away from every card.
    void emptySpaceClicked();
    /// The zoom moved to another whole percent (1 = 100%).
    void zoomChanged(qreal zoom);

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    /// Rebuilds the row index and the drawing's extent from the timeline it was last given.
    void rebuild();

    /// Where a row's card sits, in canvas units: centred on its row, shorter when it has no tags.
    QRectF cardRect(int row) const;
    /// Whether a row's card carries a line of tags, which makes it one line taller.
    bool hasTagLine(int row) const;
    /// The middle of a lane's column, in canvas units.
    qreal laneCentre(int column) const;
    /// The row whose card is under a view position, or -1.
    int rowAt(const QPointF &viewPos) const;
    /// A lane by index, or an empty one. By reference: painting asks once per row per frame.
    const core::TimelineLane &laneAt(int index) const;
    /// How much of its colour a lane keeps, blending the old focus into the new one.
    qreal laneOpacity(int lane) const;
    /// The lane `version` is drawn on: its own, or for a version that only marks another lane's
    /// snapshot, that lane's name.
    QString laneNameFor(const QString &version) const;

    /// Paints the canvas for the visible rectangle `visible` (canvas units) into `painter`.
    void drawCanvas(QPainter *painter, const QRectF &visible);
    /// The dot grid behind the cards, faded in as it becomes wide enough to read as a grid.
    void drawGrid(QPainter *painter, const QRectF &visible, qreal opacity);
    /// Dots and labels in screen pixels, for zooms where a card would be a blur.
    void drawDots(QPainter *painter, int firstRow, int lastRow, qreal dotOpacity, qreal labelOpacity);
    /// Node-style cards scaled with the canvas.
    void drawCards(QPainter *painter, int firstRow, int lastRow, qreal opacity);
    /// Above a card two versions end on: each one's name in its colour, the lane's own first.
    void drawVersionFlags(QPainter *painter, int row, const QFont &font);
    /// Drops everything worked out for drawing, after the timeline or the theme changed.
    void clearDrawingCaches();

    /// How far out the view may zoom: far enough to see the whole graph, however long it is.
    qreal minZoom() const;
    /// Re-expresses the view so `viewPos` becomes the still point of the next zoom.
    void anchorAt(const QPointF &viewPos);
    /// Glides the view so `canvasPoint` lands in the middle at `zoom`.
    void glideTo(const QPointF &canvasPoint, qreal zoom, int durationMs);
    /// Moves the view by `screenDelta` pixels, eased when `durationMs` is above 0.
    void panBy(const QPointF &screenDelta, int durationMs);
    /// Fits the graph at once and forgets that the view was moved, so the next resize fits again.
    void fitNow();
    /// Stops every movement where it is.
    void stopMotion();
    /// Keeps the middle of the view within reach of the drawing, stopping a fling at the edge.
    void clampPosition();
    /// Reads the glides at `now` into m_zoom and m_held.
    void sample(qint64 now);
    /// Asks for a repaint of everything that is not covered.
    void refresh();
    /// Starts the frame timer if anything is moving.
    void wake();
    /// Sets which row the pointer is over, easing the highlight across.
    void setHoverRow(int row);

    /// One card's title and "who" line, already shortened to fit, and its words drawn into a
    /// picture. Scaled text is drawn glyph by glyph at each new size, which is what made zooming
    /// stutter; a picture is redrawn only when its scale or its "when" changes.
    struct CardText {
        QString title;
        QString word;      ///< the convention and its colon ("fix: "), drawn in its colour before the title
        QColor wordColor;
        QList<core::TagDefinition> tags;
        QString who;
        bool ready = false;
        QPixmap picture;
        qreal pictureScale = 0;   ///< device pixels per canvas unit the picture was drawn at
        QString pictureWhen;
        quint64 pictureFrame = 0; ///< the last frame that drew it
    };

    core::Timeline m_timeline;
    QHash<QString, QStringList> m_tagSets;
    QList<core::TagDefinition> m_tagDefinitions;
    QHash<QString, int> m_rowOfSnapshot;
    QRectF m_content;
    QString m_selectedId;
    QString m_focusVersion;
    QString m_previousFocus;

    QList<CardText> m_cardText;
    int m_shownPercent = -1; ///< the zoom last announced by zoomChanged, in whole percent
    /// Per lane, the newest row this computer has; rows above it are only online and their part
    /// of the lane is drawn dashed. -1 when the lane has no such row.
    QList<int> m_firstGotRow;
    QList<int> m_picturedRows;     ///< rows whose CardText holds a picture
    quint64 m_frame = 0;           ///< paints so far, to tell which pictures are still on screen
    bool m_zoomMoving = false;     ///< the zoom is animating, so card pictures use stepped scales

    /// The levels of detail, each shown or not by the zoom and faded in or out over time.
    static constexpr int kDetailCards = 0;
    static constexpr int kDetailLabels = 1;
    static constexpr int kDetailDots = 2;
    static constexpr int kDetailGrid = 3;
    static constexpr int kDetailCount = 4;
    bool m_detailOn[kDetailCount] = {true, true, true, true};
    Glide m_detailFade[kDetailCount];
    qreal m_detailValue[kDetailCount] = {1, 1, 1, 1};
    QList<QString> m_labelText;    ///< zoomed-out labels, shortened for m_labelRoom pixels
    int m_labelRoom = -1;
    /// A card's outline at the origin and the coloured strip along its top, built once per radius:
    /// index 0 for a card without tags, 1 for one with its line of tags.
    QPainterPath m_cardBody[2];
    QPainterPath m_cardBar[2];
    qreal m_cardRadius = -1;
    QPixmap m_gridTile;            ///< one grid cell with its dot, tiled across the canvas
    int m_gridTileSide = 0;
    QRgb m_gridTileColor = 0;

    /// The view is the canvas point m_held pinned under the view position m_anchor, at m_zoom.
    QPointF m_anchor;
    QPointF m_held;
    qreal m_zoom = 1.0;
    Glide m_logZoom;               ///< natural log of the zoom
    Glide m_heldX;
    Glide m_heldY;
    Glide m_focusFade;             ///< 0 = m_previousFocus, 1 = m_focusVersion
    Glide m_hoverIn;               ///< highlight of m_hoverRow
    Glide m_hoverOut;              ///< fading highlight of m_hoverOutRow
    int m_hoverRow = -1;
    int m_hoverOutRow = -1;
    qreal m_focusBlend = 1;        ///< m_focusFade as last sampled
    qreal m_hoverInValue = 0;      ///< m_hoverIn as last sampled
    qreal m_hoverOutValue = 0;     ///< m_hoverOut as last sampled
    bool m_userMoved = false;      ///< the view was moved since it was last fitted; a resize then keeps its middle

    /// A fling after a drag: the view keeps moving at m_flingSpeed (pixels per ms), slowing down.
    bool m_flinging = false;
    QPointF m_flingSpeed;
    QPointF m_flingHeld;
    qint64 m_flingStart = 0;

    bool m_pressOnEmpty = false;
    bool m_dragging = false;       ///< a left drag on empty canvas or a middle drag is moving the view
    bool m_keyboardFocus = false;
    QPointF m_pressPos;
    QPointF m_dragLast;
    /// Recent drag positions with their times, for the speed a fling starts with.
    QList<QPair<qint64, QPointF>> m_dragTrail;

    QRect m_covered;               ///< view rectangle hidden under an opaque panel
    Clock m_clock;
    QElapsedTimer m_elapsed;
    QTimer *m_frameTimer;
};

} // namespace gitease::ui
