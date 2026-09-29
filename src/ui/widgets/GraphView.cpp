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

// Below this scale a card is too small to read, so it is drawn as a dot instead. That is what keeps
// a very long history quick to move around: no text is laid out until it could actually be read.
constexpr qreal kReadableScale = 0.55;

// The canvas grid, in scene units, and the scale below which it is left out.
constexpr qreal kGridStep = 24;
constexpr qreal kGridVisibleScale = 0.45;
// How far a press may move and still count as a click rather than the start of a pan.
constexpr int kClickSlop = 4;

constexpr qreal kMinZoom = 0.15;
constexpr qreal kMaxZoom = 2.0;

} // namespace

GraphView::GraphView(QWidget *parent)
    : QGraphicsView(parent)
    , m_scene(new QGraphicsScene(this))
{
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

    connect(&Theme::instance(), &Theme::changed, viewport(), QOverload<>::of(&QWidget::update));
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
    const qreal scale = std::max(transform().m11(), kMinZoom);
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
    const int column = m_timeline.lanes.value(m_timeline.rows[row].lane).column;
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

    const bool readable = transform().m11() >= kReadableScale;
    const QColor ink = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    const QDateTime now = QDateTime::currentDateTime(); // "2 h ago" is worked out once per repaint

    // Only the rows the viewport actually covers are drawn.
    const int firstRow = std::max(0, int((rect.top() - kMargin) / kRowHeight) - 1);
    const int lastRow = std::min(int(m_timeline.rows.size()) - 1,
                                 int((rect.bottom() - kMargin) / kRowHeight) + 1);

    // ---- The lines each version runs along ----
    for (const core::TimelineLane &lane : m_timeline.lanes) {
        if (lane.topRow < 0 || lane.bottomRow < 0)
            continue;
        const qreal x = laneCentre(lane.column);
        const qreal top = kMargin + lane.topRow * kRowHeight + kCardHeight / 2;
        const qreal bottom = kMargin + lane.bottomRow * kRowHeight + kCardHeight / 2;
        if (bottom < rect.top() || top > rect.bottom())
            continue;
        QPen pen(theme.versionColor(lane.colorIndex), lane.isCurrent ? 3.0 : 2.0);
        painter->setPen(pen);
        painter->drawLine(QPointF(x, top), QPointF(x, bottom));
    }

    // ---- Where a version began, and where its work was brought in ----
    for (const core::TimelineArrow &arrow : m_timeline.arrows) {
        const qreal y = kMargin + arrow.row * kRowHeight + kCardHeight / 2;
        if (y < rect.top() - kRowHeight || y > rect.bottom() + kRowHeight)
            continue;
        const int fromColumn = m_timeline.lanes.value(arrow.fromLane).column;
        const int toColumn = m_timeline.lanes.value(arrow.toLane).column;
        const core::TimelineLane &source = m_timeline.lanes.value(
            arrow.kind == core::TimelineArrow::Kind::Started ? arrow.toLane : arrow.fromLane);
        QPen pen(theme.versionColor(source.colorIndex), 2.0, Qt::SolidLine, Qt::RoundCap);
        painter->setPen(pen);

        const qreal fromX = laneCentre(fromColumn);
        const qreal toX = laneCentre(toColumn);
        QPainterPath path;
        path.moveTo(fromX, y);
        path.cubicTo((fromX + toX) / 2, y, (fromX + toX) / 2, y, toX, y);
        painter->drawPath(path);

        // A small head so the direction is readable without a legend.
        const qreal direction = toX > fromX ? -1.0 : 1.0;
        painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7, y - 5));
        painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7, y + 5));
    }

    // ---- The snapshots themselves ----
    for (int row = firstRow; row <= lastRow; ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        const core::TimelineLane &lane = m_timeline.lanes.value(entry.lane);
        const QColor laneColor = entry.isKept ? theme.color(QStringLiteral("color.keptWork"))
                                              : theme.versionColor(lane.colorIndex);
        const QRectF card = cardRect(row);

        if (!readable) {
            // Far out: a dot per snapshot, so the shape of the history still reads.
            painter->setPen(Qt::NoPen);
            painter->setBrush(laneColor);
            painter->drawEllipse(QPointF(card.center().x(), card.top() + kCardHeight / 2),
                                 kDotRadius, kDotRadius);
            continue;
        }

        // A card reads like a node on a graph editor's canvas: a raised body, a quiet outline, and a
        // header bar in the version's colour so it belongs to its lane at a glance.
        const bool chosen = !entry.isKept && entry.snapshot.id == m_selectedId;
        const qreal radius = theme.radius(QStringLiteral("md"));
        QPainterPath body;
        body.addRoundedRect(card, radius, radius);
        painter->fillPath(body, theme.color(chosen ? QStringLiteral("color.bg.selected")
                                                   : QStringLiteral("color.bg.raised")));

        painter->save();
        painter->setClipPath(body);
        painter->fillRect(QRectF(card.left(), card.top(), card.width(), 4), laneColor);
        painter->restore();

        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(chosen ? laneColor : theme.color(QStringLiteral("color.line.subtle")),
                             chosen ? 2.0 : 1.0));
        painter->drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

        const QRectF text = card.adjusted(12, 10, -10, -6);
        QFont titleFont = font();
        titleFont.setBold(true);
        painter->setFont(titleFont);
        painter->setPen(ink);
        const QString title = entry.isKept ? KeptWorkText::title(entry.kept) : entry.snapshot.subject;
        painter->drawText(QRectF(text.left(), text.top(), text.width(), text.height() / 2),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          fontMetrics().elidedText(title, Qt::ElideRight, int(text.width())));

        // Who saved it and when, which is what tells two similar-looking snapshots apart (docs/07).
        painter->setFont(themeFont(QStringLiteral("sm")));
        painter->setPen(muted);
        const QFontMetrics smallMetrics(themeFont(QStringLiteral("sm")));
        const QRectF detailRect(text.left(), text.center().y(), text.width(), text.height() / 2);
        const QString when = entry.isKept
            ? TimelineDelegate::friendlyTime(entry.kept.when, now)
            : TimelineDelegate::friendlyTime(entry.snapshot.when, now);
        const QString who = entry.isKept ? KeptWorkText::reason(entry.kept) : entry.snapshot.authorName;
        const int whenWidth = smallMetrics.horizontalAdvance(when) + 8;
        painter->drawText(detailRect.adjusted(0, 0, -whenWidth, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(who, Qt::ElideRight, int(detailRect.width()) - whenWidth));
        painter->drawText(detailRect, Qt::AlignRight | Qt::AlignVCenter, when);

        // Where the project folder is right now.
        if (row == m_timeline.headRow) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(laneColor);
            painter->drawEllipse(QPointF(card.left() - 12, card.center().y()), kDotRadius, kDotRadius);
        }
    }
}

bool GraphView::viewportEvent(QEvent *event)
{
    // Hovering a card says the whole of what the card had to shorten (docs/07).
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const QPointF where = mapToScene(help->pos());
        for (int row = 0; row < m_timeline.rows.size(); ++row) {
            if (!cardRect(row).contains(where))
                continue;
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
    if (at != m_rowOfSnapshot.constEnd())
        ensureVisible(cardRect(*at), 60, 60);
    viewport()->update();
}

int GraphView::rowAt(const QPoint &viewportPos) const
{
    const QPointF where = mapToScene(viewportPos);
    for (int row = 0; row < m_timeline.rows.size(); ++row) {
        if (cardRect(row).contains(where))
            return row;
    }
    return -1;
}

void GraphView::mousePressEvent(QMouseEvent *event)
{
    m_pressOnEmpty = false;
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

void GraphView::mouseReleaseEvent(QMouseEvent *event)
{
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
    if (transform().m11() < kGridVisibleScale)
        return;
    const qreal left = std::floor(rect.left() / kGridStep) * kGridStep;
    const qreal top = std::floor(rect.top() / kGridStep) * kGridStep;
    QList<QPointF> dots;
    dots.reserve(int((rect.width() / kGridStep + 2) * (rect.height() / kGridStep + 2)));
    for (qreal y = top; y <= rect.bottom(); y += kGridStep) {
        for (qreal x = left; x <= rect.right(); x += kGridStep)
            dots.append(QPointF(x, y));
    }
    painter->save();
    painter->setPen(QPen(Theme::instance().color(QStringLiteral("color.line.subtle")), 2.0 / transform().m11(),
                         Qt::SolidLine, Qt::RoundCap));
    painter->drawPoints(dots.constData(), int(dots.size()));
    painter->restore();
}

void GraphView::mouseDoubleClickEvent(QMouseEvent *event)
{
    const QPointF where = mapToScene(event->pos());
    for (int row = 0; row < m_timeline.rows.size(); ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        if (!entry.isKept && cardRect(row).contains(where)) {
            emit snapshotOpened(entry.snapshot);
            return;
        }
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
    if (event->angleDelta().y() != 0)
        applyZoom(event->angleDelta().y() > 0 ? 1.15 : 1 / 1.15);
    event->accept();
}

void GraphView::applyZoom(qreal factor)
{
    const qreal wanted = qBound(kMinZoom, m_zoom * factor, kMaxZoom);
    if (qFuzzyCompare(wanted, m_zoom))
        return;
    const qreal step = wanted / m_zoom;
    m_zoom = wanted;
    scale(step, step);
    updateRoam();
}

void GraphView::zoomBy(qreal factor)
{
    const ViewportAnchor anchor = transformationAnchor();
    setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    applyZoom(factor);
    setTransformationAnchor(anchor);
}

void GraphView::fitGraph()
{
    if (m_timeline.rows.isEmpty())
        return;
    resetTransform();
    m_zoom = 1.0;
    const QRectF whole = m_content;
    const QSizeF room = viewport()->size();
    if (whole.width() > room.width()) {
        // Only ever shrink to fit: blowing a small history up to fill the window looks broken.
        const qreal factor = qBound(kMinZoom, room.width() / whole.width(), 1.0);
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
