#include "ui/widgets/GraphView.h"

#include "core/i18n/Localization.h"
#include "ui/KeptWorkText.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/theme/Theme.h"

#include <QDateTime>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QHelpEvent>
#include <QPainterPath>
#include <QToolTip>
#include <QVariantAnimation>

#include "ui/theme/Motion.h"
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

// The shape of the canvas. Kept here rather than in the theme because they are the geometry of the
// drawing itself, not a look someone would want to retune by hand.
constexpr qreal kLaneWidth = 300;
constexpr qreal kCardWidth = 272;
constexpr qreal kCardHeight = 62;
constexpr qreal kRowHeight = 86;
constexpr qreal kMargin = 28;
constexpr qreal kDotRadius = 5;

// Below this scale a card is too small to read, so the graph changes how it draws rather than
// shrinking everything into hairlines. Three levels, chosen by how many pixels a row gets:
//   cards   - the full node-style card, scaled with the canvas;
//   labels  - a dot per snapshot and its title beside it in normal-sized text, so a long history
//             can be read as an overview at a zoom where cards would be a blur;
//   dots    - only the dots, for a history too long for any text;
// and below that, only the version lines. Lines and dots keep their size on screen at every zoom.
constexpr qreal kReadableScale = 0.55;
constexpr qreal kLabelRowPixels = 15;
constexpr qreal kDotRowPixels = 2.5;
// A faded version (another one is in focus) keeps this much of its colour.
constexpr qreal kFadedOpacity = 0.18;

// The canvas grid, in scene units, and the scale below which it is left out.
constexpr qreal kGridStep = 24;
constexpr qreal kGridVisibleScale = 0.45;
// How far a press may move and still count as a click rather than the start of a pan.
constexpr int kClickSlop = 4;

// Zooming out stops at whatever shows the whole graph (never before this), and never goes past
// the floor, where even the lines would merge.
constexpr qreal kMinZoom = 0.15;
constexpr qreal kZoomFloor = 0.002;
constexpr qreal kMaxZoom = 4.0;

// A colour pushed back by `opacity`.
QColor fadedColor(QColor color, qreal opacity)
{
    color.setAlphaF(color.alphaF() * opacity);
    return color;
}

} // namespace

GraphView::GraphView(QWidget *parent)
    : QGraphicsView(parent)
    , m_scene(new QGraphicsScene(this))
    , m_zoomGlide(new QVariantAnimation(this))
    , m_panGlide(new QVariantAnimation(this))
{
    m_zoomGlide->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_zoomGlide, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { zoomAround(value.toReal(), m_zoomAnchor); });
    m_panGlide->setEasingCurve(QEasingCurve::InOutCubic);
    connect(m_panGlide, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { centerOn(value.toPointF()); });
    setScene(m_scene);
    setRenderHint(QPainter::Antialiasing, true);
    setRenderHint(QPainter::TextAntialiasing, true);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setFrameShape(QFrame::NoFrame);
    // Moved by dragging, the wheel and the zoom buttons; scroll bars would only say how much empty
    // room is around the drawing.
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Everything is painted in drawBackground against the visible rectangle, so the scene holds no
    // items and Qt has nothing to index. That is the culling: off-screen rows are never touched.
    setCacheMode(QGraphicsView::CacheNone);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        clearDrawingCaches();
        viewport()->update();
    });
}

const core::TimelineLane &GraphView::laneAt(int index) const
{
    static const core::TimelineLane none;
    return index >= 0 && index < m_timeline.lanes.size() ? m_timeline.lanes.at(index) : none;
}

void GraphView::clearDrawingCaches()
{
    m_cardText = QList<CardText>(m_timeline.rows.size());
    m_labelText.clear();
    m_labelRoom = -1;
    m_cardRadius = -1;
    m_gridTileSide = 0;
}

void GraphView::setTimeline(const core::Timeline &timeline)
{
    const bool sameShape = timeline.rows.size() == m_timeline.rows.size()
        && timeline.columnCount == m_timeline.columnCount;
    const QPointF centre = mapToScene(viewport()->rect().center());

    m_timeline = timeline;
    rebuild();

    if (sameShape)
        centerOn(centre); // a refresh should not move the person somewhere else
    else
        fitGraph();
}

void GraphView::rebuild()
{
    m_rowOfSnapshot.clear();
    for (int row = 0; row < m_timeline.rows.size(); ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        if (!entry.isKept)
            m_rowOfSnapshot.insert(entry.snapshot.id, row);
    }
    clearDrawingCaches();

    const qreal width = kMargin * 2 + std::max(1, m_timeline.columnCount) * kLaneWidth;
    const qreal height = kMargin * 2 + std::max(1, int(m_timeline.rows.size())) * kRowHeight;
    m_content = QRectF(0, 0, width, height);
    updateRoam();
    viewport()->update();
}

void GraphView::updateRoam()
{
    // Two viewports of room on every side at the current zoom: enough to drag any card to any
    // corner, and recomputed as the zoom changes so zooming out never walls the canvas in.
    const qreal scale = std::max(transform().m11(), kZoomFloor);
    const qreal roomX = 2 * viewport()->width() / scale;
    const qreal roomY = 2 * viewport()->height() / scale;
    m_scene->setSceneRect(m_content.adjusted(-roomX, -roomY, roomX, roomY));
}

qreal GraphView::laneCentre(int column) const
{
    return kMargin + column * kLaneWidth + kLaneWidth / 2;
}

QRectF GraphView::cardRect(int row) const
{
    if (row < 0 || row >= m_timeline.rows.size())
        return {};
    const int column = laneAt(m_timeline.rows[row].lane).column;
    const qreal centre = laneCentre(column);
    return QRectF(centre - kCardWidth / 2, kMargin + row * kRowHeight, kCardWidth, kCardHeight);
}

void GraphView::drawBackground(QPainter *painter, const QRectF &rect)
{
    const Theme &theme = Theme::instance();
    painter->fillRect(rect, theme.color(QStringLiteral("color.bg.canvas")));
    drawGrid(painter, rect);
    if (m_timeline.rows.isEmpty())
        return;

    const qreal zoom = transform().m11();
    const qreal rowPixels = kRowHeight * zoom;
    const bool readable = zoom >= kReadableScale;
    const bool labels = !readable && rowPixels >= kLabelRowPixels;
    const bool dots = !readable && rowPixels >= kDotRowPixels;
    // One screen pixel in scene units once zoomed out, so lines never thin into nothing.
    const qreal pixel = std::max(1.0, 1.0 / zoom);
    const QColor ink = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    const QDateTime now = QDateTime::currentDateTime(); // "2 h ago" is worked out once per repaint

    // Only the rows the viewport actually covers are drawn.
    const int firstRow = std::max(0, int((rect.top() - kMargin) / kRowHeight) - 1);
    const int lastRow = std::min(int(m_timeline.rows.size()) - 1,
                                 int((rect.bottom() - kMargin) / kRowHeight) + 1);

    // ---- The lines each version runs along ----
    for (int laneIndex = 0; laneIndex < m_timeline.lanes.size(); ++laneIndex) {
        const core::TimelineLane &lane = m_timeline.lanes[laneIndex];
        if (lane.topRow < 0 || lane.bottomRow < 0)
            continue;
        const qreal x = laneCentre(lane.column);
        const qreal top = kMargin + lane.topRow * kRowHeight + kCardHeight / 2;
        const qreal bottom = kMargin + lane.bottomRow * kRowHeight + kCardHeight / 2;
        if (bottom < rect.top() || top > rect.bottom())
            continue;
        QColor color = theme.versionColor(lane.colorIndex);
        if (faded(laneIndex))
            color = fadedColor(color, kFadedOpacity);
        painter->setPen(QPen(color, (lane.isCurrent ? 3.0 : 2.0) * pixel));
        painter->drawLine(QPointF(x, std::max(top, rect.top() - kRowHeight)),
                          QPointF(x, std::min(bottom, rect.bottom() + kRowHeight)));
    }

    // ---- Where a version began, and where its work was brought in ----
    if (rowPixels >= kDotRowPixels) {
        for (const core::TimelineArrow &arrow : m_timeline.arrows) {
            const qreal y = kMargin + arrow.row * kRowHeight + kCardHeight / 2;
            if (y < rect.top() - kRowHeight || y > rect.bottom() + kRowHeight)
                continue;
            const int fromColumn = laneAt(arrow.fromLane).column;
            const int toColumn = laneAt(arrow.toLane).column;
            const int sourceLane = arrow.kind == core::TimelineArrow::Kind::Started ? arrow.toLane : arrow.fromLane;
            QColor color = theme.versionColor(laneAt(sourceLane).colorIndex);
            if (faded(arrow.fromLane) && faded(arrow.toLane))
                color = fadedColor(color, kFadedOpacity);
            painter->setPen(QPen(color, 2.0 * pixel, Qt::SolidLine, Qt::RoundCap));
            painter->setBrush(Qt::NoBrush);

            const qreal fromX = laneCentre(fromColumn);
            const qreal toX = laneCentre(toColumn);
            QPainterPath path;
            path.moveTo(fromX, y);
            path.cubicTo((fromX + toX) / 2, y, (fromX + toX) / 2, y, toX, y);
            painter->drawPath(path);

            // A small head so the direction is readable without a legend.
            const qreal direction = toX > fromX ? -1.0 : 1.0;
            painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7 * pixel, y - 5 * pixel));
            painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7 * pixel, y + 5 * pixel));
        }
    }

    // ---- The snapshots themselves ----
    if (!readable) {
        if (!dots)
            return; // too far out for anything but the lines
        // Dots and labels are drawn in screen pixels, so they stay crisp and the same size at any
        // zoom; the canvas only decides where they go.
        const QTransform toScreen = painter->worldTransform();
        painter->save();
        painter->resetTransform();
        const qreal radius = std::clamp(rowPixels * 0.3, 1.5, 5.0);
        const QFont labelFont = themeFont(QStringLiteral("sm"));
        const QFontMetrics labelMetrics(labelFont);
        painter->setFont(labelFont);
        const qreal laneRoom = kLaneWidth * zoom - radius * 2 - 10;
        if (int(laneRoom) != m_labelRoom) {
            m_labelRoom = int(laneRoom);
            m_labelText = QList<QString>(m_timeline.rows.size());
        }
        const QColor keptColor = theme.color(QStringLiteral("color.keptWork"));
        for (int row = firstRow; row <= lastRow; ++row) {
            const core::TimelineRow &entry = m_timeline.rows[row];
            const bool pushedBack = faded(entry.lane);
            QColor color = entry.isKept ? keptColor : theme.versionColor(laneAt(entry.lane).colorIndex);
            if (pushedBack)
                color = fadedColor(color, kFadedOpacity);
            const QRectF card = cardRect(row);
            const QPointF centre = toScreen.map(QPointF(card.center().x(), card.top() + kCardHeight / 2));
            const bool chosen = !entry.isKept && entry.snapshot.id == m_selectedId;
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawEllipse(centre, radius, radius);
            if (chosen || row == m_timeline.headRow) {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(chosen ? ink : color, 1.5));
                painter->drawEllipse(centre, radius + 3, radius + 3);
            }
            if (!labels || laneRoom < 40)
                continue;
            QString &label = m_labelText[row];
            if (label.isNull()) {
                const QString title = entry.isKept ? KeptWorkText::title(entry.kept) : entry.snapshot.subject;
                label = labelMetrics.elidedText(title, Qt::ElideRight, m_labelRoom);
                if (label.isNull())
                    label = QStringLiteral("");
            }
            painter->setPen(pushedBack ? fadedColor(muted, 0.6) : (chosen ? ink : muted));
            const QRectF textRect(centre.x() + radius + 8, centre.y() - rowPixels / 2, laneRoom, rowPixels);
            painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, label);
        }
        painter->restore();
        return;
    }

    const qreal radius = theme.radius(QStringLiteral("md"));
    if (radius != m_cardRadius) {
        m_cardRadius = radius;
        m_cardBody = QPainterPath();
        m_cardBody.addRoundedRect(QRectF(0, 0, kCardWidth, kCardHeight), radius, radius);
        QPainterPath strip;
        strip.addRect(QRectF(0, 0, kCardWidth, 4));
        m_cardBar = m_cardBody.intersected(strip);
    }
    const QColor raised = theme.color(QStringLiteral("color.bg.raised"));
    const QColor selectedFill = theme.color(QStringLiteral("color.bg.selected"));
    const QColor outline = theme.color(QStringLiteral("color.line.subtle"));
    const QColor keptColor = theme.color(QStringLiteral("color.keptWork"));
    QFont titleFont = font();
    titleFont.setBold(true);
    const QFontMetrics titleMetrics(titleFont);
    const QFont smallFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics smallMetrics(smallFont);
    const QRectF textArea = QRectF(0, 0, kCardWidth, kCardHeight).adjusted(12, 10, -10, -6);

    for (int row = firstRow; row <= lastRow; ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        const bool pushedBack = faded(entry.lane);
        const QColor laneColor = entry.isKept ? keptColor : theme.versionColor(laneAt(entry.lane).colorIndex);
        const QRectF card = cardRect(row);
        const QString when = entry.isKept ? TimelineDelegate::friendlyTime(entry.kept.when, now)
                                          : TimelineDelegate::friendlyTime(entry.snapshot.when, now);
        const int whenWidth = smallMetrics.horizontalAdvance(when) + 8;

        CardText &text = m_cardText[row];
        if (!text.ready) {
            const QString title = entry.isKept ? KeptWorkText::title(entry.kept) : entry.snapshot.subject;
            const QString who = entry.isKept ? KeptWorkText::reason(entry.kept) : entry.snapshot.authorName;
            text.title = titleMetrics.elidedText(title, Qt::ElideRight, int(textArea.width()));
            text.who = smallMetrics.elidedText(who, Qt::ElideRight, int(textArea.width()) - whenWidth - 24);
            text.ready = true;
        }

        if (pushedBack)
            painter->setOpacity(kFadedOpacity + 0.12);
        painter->translate(card.topLeft());

        // A card reads like a node on a graph editor's canvas: a raised body, a quiet outline, and a
        // header bar in the version's colour so it belongs to its lane at a glance.
        const bool chosen = !entry.isKept && entry.snapshot.id == m_selectedId;
        painter->fillPath(m_cardBody, chosen ? selectedFill : raised);
        painter->fillPath(m_cardBar, laneColor);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(chosen ? laneColor : outline, chosen ? 2.0 : 1.0));
        painter->drawPath(m_cardBody);

        painter->setFont(titleFont);
        painter->setPen(ink);
        painter->drawText(QRectF(textArea.left(), textArea.top(), textArea.width(), textArea.height() / 2),
                          Qt::AlignLeft | Qt::AlignVCenter, text.title);

        // Who saved it and when, which is what tells two similar-looking snapshots apart (docs/07).
        painter->setFont(smallFont);
        painter->setPen(muted);
        const QRectF detailRect(textArea.left(), textArea.center().y(), textArea.width(), textArea.height() / 2);
        painter->drawText(detailRect.adjusted(0, 0, -whenWidth, 0), Qt::AlignLeft | Qt::AlignVCenter, text.who);
        painter->drawText(detailRect, Qt::AlignRight | Qt::AlignVCenter, when);

        // Where the project folder is right now.
        if (row == m_timeline.headRow) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(laneColor);
            painter->drawEllipse(QPointF(-12, kCardHeight / 2), kDotRadius, kDotRadius);
        }
        painter->translate(-card.topLeft());
        if (pushedBack)
            painter->setOpacity(1.0);
    }
}

// Whether a lane is drawn pushed back, because another version is in focus.
bool GraphView::faded(int lane) const
{
    return !m_focusVersion.isEmpty() && laneAt(lane).name != m_focusVersion;
}

// Every version with a line on the canvas, left to right, each name once.
QStringList GraphView::versionNames() const
{
    QList<const core::TimelineLane *> ordered;
    for (const core::TimelineLane &lane : m_timeline.lanes) {
        if (lane.nameKnown && !lane.name.isEmpty())
            ordered.append(&lane);
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const core::TimelineLane *a, const core::TimelineLane *b) { return a->column < b->column; });
    QStringList names;
    for (const core::TimelineLane *lane : std::as_const(ordered)) {
        if (!names.contains(lane->name))
            names.append(lane->name);
    }
    return names;
}

// The colour a version's line is drawn in; the first lane with that name decides.
QColor GraphView::versionColor(const QString &name) const
{
    for (const core::TimelineLane &lane : m_timeline.lanes) {
        if (lane.name == name)
            return Theme::instance().versionColor(lane.colorIndex);
    }
    return Theme::instance().color(QStringLiteral("color.text.muted"));
}

// Brings one version forward and moves the view to its newest snapshot.
void GraphView::setFocusVersion(const QString &name)
{
    m_focusVersion = name;
    viewport()->update();
    if (name.isEmpty())
        return;
    // To the version's newest snapshot, or the top of its line when it has none of its own.
    for (const core::TimelineLane &lane : std::as_const(m_timeline.lanes)) {
        if (lane.name != name)
            continue;
        const int row = lane.tipRow >= 0 ? lane.tipRow : lane.topRow;
        if (row >= 0)
            glideTo(QPointF(cardRect(row).center().x(), cardRect(row).top() + viewport()->height() / (3 * transform().m11())));
        return;
    }
}

bool GraphView::viewportEvent(QEvent *event)
{
    // Hovering a card says the whole of what the card had to shorten (docs/07).
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (const int row = rowAt(help->pos()); row >= 0) {
            const core::TimelineRow &entry = m_timeline.rows[row];
            const QDateTime now = QDateTime::currentDateTime();
            const QString tip = entry.isKept
                ? KeptWorkText::title(entry.kept) + QLatin1Char(0x0a) + KeptWorkText::reason(entry.kept)
                      + QStringLiteral(" · ") + TimelineDelegate::friendlyTime(entry.kept.when, now)
                : entry.snapshot.subject + QLatin1Char(0x0a)
                      + core::L(QStringLiteral("history.savedByPersonSnapshot"),
                                {{QStringLiteral("person"), entry.snapshot.authorName},
                                 {QStringLiteral("snapshot"), TimelineDelegate::friendlyTime(entry.snapshot.when, now)}});
            QToolTip::showText(help->globalPos(), tip, this);
            return true;
        }
        QToolTip::hideText();
        return true;
    }
    return QGraphicsView::viewportEvent(event);
}

void GraphView::selectSnapshot(const QString &snapshotId)
{
    m_selectedId = snapshotId;
    const auto at = m_rowOfSnapshot.constFind(snapshotId);
    if (at != m_rowOfSnapshot.constEnd()) {
        const QRectF card = cardRect(*at);
        const QRectF seen = mapToScene(viewport()->rect()).boundingRect().adjusted(40, 40, -40, -40);
        if (!seen.contains(card))
            glideTo(card.center());
    }
    viewport()->update();
}

int GraphView::rowAt(const QPoint &viewportPos) const
{
    // Straight from the position: rows are evenly spaced, so a long history costs nothing here.
    const QPointF where = mapToScene(viewportPos);
    const int row = int(std::floor((where.y() - kMargin) / kRowHeight));
    if (row < 0 || row >= m_timeline.rows.size())
        return -1;
    const QRectF card = cardRect(row);
    if (transform().m11() >= kReadableScale)
        return card.contains(where) ? row : -1;
    // Zoomed out a card is only a dot and a label: its whole slot in the lane counts, or it could
    // never be hit.
    return std::abs(where.x() - card.center().x()) <= kLaneWidth / 2 ? row : -1;
}

void GraphView::mousePressEvent(QMouseEvent *event)
{
    m_pressOnEmpty = false;
    // The middle button moves the canvas anywhere, over cards too, as in a node-graph editor.
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_panLast = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        const int row = rowAt(event->pos());
        if (row >= 0) {
            const core::TimelineRow &entry = m_timeline.rows[row];
            if (entry.isKept) {
                m_selectedId.clear();
                viewport()->update();
                emit keptWorkChosen(entry.kept);
            } else {
                m_selectedId = entry.snapshot.id;
                viewport()->update();
                emit snapshotChosen(entry.snapshot);
            }
            return; // the press chose a card, so it must not also start a drag
        }
        m_pressOnEmpty = true;
        m_pressPos = event->pos();
    }
    QGraphicsView::mousePressEvent(event);
}

void GraphView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_panning) {
        const QPoint delta = event->pos() - m_panLast;
        m_panLast = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void GraphView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && m_panning) {
        m_panning = false;
        viewport()->setCursor(Qt::OpenHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
    // A press and release on bare canvas without moving is a click on empty space; anything that
    // moved was a pan and closes nothing.
    if (event->button() == Qt::LeftButton && m_pressOnEmpty
        && (event->pos() - m_pressPos).manhattanLength() <= kClickSlop) {
        m_selectedId.clear();
        viewport()->update();
        emit emptySpaceClicked();
    }
    m_pressOnEmpty = false;
}

void GraphView::drawGrid(QPainter *painter, const QRectF &rect) const
{
    const qreal zoom = transform().m11();
    if (zoom < kGridVisibleScale)
        return;
    const qreal dpr = viewport()->devicePixelRatioF();
    const int side = std::max(4, int(std::lround(kGridStep * zoom * dpr)));
    const QColor color = Theme::instance().color(QStringLiteral("color.line.subtle"));
    if (side != m_gridTileSide || color.rgba() != m_gridTileColor) {
        m_gridTileSide = side;
        m_gridTileColor = color.rgba();
        m_gridTile = QPixmap(side, side);
        m_gridTile.fill(Qt::transparent);
        QPainter tile(&m_gridTile);
        tile.setRenderHint(QPainter::Antialiasing);
        tile.setPen(Qt::NoPen);
        tile.setBrush(color);
        tile.drawEllipse(QPointF(side / 2.0, side / 2.0), dpr, dpr);
        tile.end();
        m_gridTile.setDevicePixelRatio(dpr);
    }
    // One cell drawn once and tiled in screen pixels, pinned to the scene's origin so it pans with
    // the drawing. Thousands of separate dots per frame were most of what made dragging stutter.
    const QPointF origin = painter->worldTransform().map(QPointF(0, 0));
    const qreal cell = side / dpr;
    painter->save();
    const QRectF target = painter->worldTransform().mapRect(rect);
    painter->resetTransform();
    QBrush brush(m_gridTile);
    brush.setTransform(QTransform::fromTranslate(std::fmod(origin.x() - cell / 2, cell), std::fmod(origin.y() - cell / 2, cell)));
    painter->fillRect(target, brush);
    painter->restore();
}

void GraphView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (const int row = rowAt(event->pos()); row >= 0 && !m_timeline.rows[row].isKept) {
        emit snapshotOpened(m_timeline.rows[row].snapshot);
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void GraphView::wheelEvent(QWheelEvent *event)
{
    // On the canvas the wheel zooms, as in a node-graph editor, under the pointer; Ctrl+wheel moves
    // up and down and Shift+wheel sideways (the owner's choice, 2026-09-29).
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    if (modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier)) {
        const int delta = event->angleDelta().y() != 0 ? event->angleDelta().y() : event->angleDelta().x();
        QScrollBar *bar = modifiers.testFlag(Qt::ShiftModifier) ? horizontalScrollBar() : verticalScrollBar();
        bar->setValue(bar->value() - delta);
        event->accept();
        return;
    }
    if (event->angleDelta().y() != 0) {
        // A notch is a fixed step, however far the mouse's own notch is; touchpads send many
        // small ones, which the glide turns into one smooth movement.
        const qreal notches = event->angleDelta().y() / 120.0;
        glideZoom(std::pow(1.2, notches), event->position().toPoint());
    }
    event->accept();
}

qreal GraphView::minZoom() const
{
    if (m_content.isEmpty() || viewport()->width() <= 0 || viewport()->height() <= 0)
        return kMinZoom;
    const qreal whole = std::min(viewport()->width() / m_content.width(), viewport()->height() / m_content.height());
    return std::clamp(whole * 0.8, kZoomFloor, kMinZoom);
}

void GraphView::zoomBy(qreal factor)
{
    glideZoom(factor, viewport()->rect().center());
}

void GraphView::glideZoom(qreal factor, const QPoint &anchor)
{
    const bool gliding = m_zoomGlide->state() == QAbstractAnimation::Running;
    const qreal target = qBound(minZoom(), (gliding ? m_zoomTarget : m_zoom) * factor, kMaxZoom);
    m_zoomAnchor = anchor;
    const int ms = Motion::duration(QStringLiteral("normal"));
    if (ms <= 0) {
        zoomAround(target, anchor);
        return;
    }
    m_zoomTarget = target;
    m_zoomGlide->stop();
    m_zoomGlide->setDuration(ms);
    m_zoomGlide->setStartValue(m_zoom);
    m_zoomGlide->setEndValue(target);
    m_zoomGlide->start();
}

void GraphView::zoomAround(qreal zoom, const QPointF &anchor)
{
    if (zoom <= 0 || qFuzzyCompare(zoom, m_zoom))
        return;
    const QPointF held = mapToScene(anchor.toPoint());
    const ViewportAnchor previous = transformationAnchor();
    setTransformationAnchor(QGraphicsView::NoAnchor);
    const qreal step = zoom / m_zoom;
    m_zoom = zoom;
    scale(step, step);
    updateRoam();
    setTransformationAnchor(previous);
    // Put the held scene point back under the anchor.
    const QPointF drift = QPointF(mapFromScene(held)) - anchor;
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + int(std::lround(drift.x())));
    verticalScrollBar()->setValue(verticalScrollBar()->value() + int(std::lround(drift.y())));
}

void GraphView::glideTo(const QPointF &scenePoint)
{
    const int ms = Motion::duration(QStringLiteral("slow"));
    m_panGlide->stop();
    if (ms <= 0) {
        centerOn(scenePoint);
        return;
    }
    m_panGlide->setDuration(ms * 2); // a longer way to travel than a hover; still under half a second
    m_panGlide->setStartValue(mapToScene(viewport()->rect().center()));
    m_panGlide->setEndValue(scenePoint);
    m_panGlide->start();
}

void GraphView::fitGraph()
{
    if (m_timeline.rows.isEmpty())
        return;
    m_zoomGlide->stop();
    m_panGlide->stop();
    resetTransform();
    m_zoom = 1.0;
    const QRectF whole = m_content;
    const QSizeF room = viewport()->size();
    if (whole.width() > room.width()) {
        // Only ever shrink to fit: blowing a small history up to fill the window looks broken.
        const qreal factor = qBound(minZoom(), room.width() / whole.width(), 1.0);
        m_zoom = factor;
        scale(factor, factor);
    }
    updateRoam();
    // The top of the history, centred across: the newest snapshots are what a person looks for first.
    centerOn(whole.center().x(), whole.top() + viewport()->height() / (2 * m_zoom));
}

void GraphView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    updateRoam();
    viewport()->update();
}

} // namespace gitease::ui
