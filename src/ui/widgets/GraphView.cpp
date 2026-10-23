#include "ui/TagLook.h"
#include "ui/components/Paint.h"
#include "ui/widgets/GraphView.h"
#include "core/model/SnapshotTags.h"

#include "core/i18n/Localization.h"
#include "ui/KeptWorkText.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDateTime>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QScreen>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace gitease::ui {
namespace {

/// The geometry of the drawing, in canvas units. Not theme tokens: they are the shape of the graph
/// itself, not a look someone would retune by hand.
constexpr qreal kLaneWidth = 300;
constexpr qreal kCardWidth = 272;
constexpr qreal kCardHeight = 84;
/// A card with no tags: its title line and its author line, with no empty line between them.
constexpr qreal kPlainCardHeight = 60;
constexpr qreal kCardBarHeight = 4;
constexpr qreal kRowHeight = 108;
constexpr qreal kMargin = 28;
constexpr qreal kDotRadius = 5;

/// Level of detail, chosen by zoom and by how many pixels a row gets: cards from kReadableScale,
/// dots with labels from kLabelRowPixels, bare dots from kDotRowPixels, and only the lines below.
/// A level that comes or goes fades over time; it leaves a little below where it arrived
/// (kDetailHysteresis), so a zoom resting on a threshold never flickers between two.
constexpr qreal kReadableScale = 0.55;
constexpr qreal kLabelRowPixels = 15;
constexpr qreal kDotRowPixels = 2.5;
constexpr qreal kGridStep = 24;
constexpr qreal kGridVisibleScale = 0.45;
constexpr qreal kDetailHysteresis = 0.94;

/// How much colour a version keeps while another is in focus: lines and dots, then cards.
constexpr qreal kFadedOpacity = 0.18;
constexpr qreal kFadedCardOpacity = 0.3;

/// How far a press may move and still count as a click.
constexpr qreal kClickSlop = 4;

/// Zooming out stops at whatever shows the whole graph (never before kMinZoom) and never past the
/// floor, where even the lines would merge.
constexpr qreal kMinZoom = 0.15;
constexpr qreal kZoomFloor = 0.002;
constexpr qreal kMaxZoom = 4.0;
/// One mouse-wheel notch, and the zoom it asks for.
constexpr int kNotch = 120;
constexpr qreal kNotchZoom = 1.2;
/// Screen pixels one unit of a touchpad's angle delta moves the canvas, when it gives no pixels.
constexpr qreal kPixelsPerAngle = 0.5;
/// Screen pixels an arrow key moves the canvas.
constexpr qreal kKeyStep = 80;

/// A fling: how quickly it slows (time constant, ms), the slowest drag that starts one and the speed
/// at which it stops (pixels per ms), and how much of the drag's end measures its speed (ms).
constexpr qreal kFlingDecay = 325;
constexpr qreal kFlingStartSpeed = 0.3;
constexpr qreal kFlingStopSpeed = 0.02;
constexpr qint64 kFlingSampleWindow = 80;
constexpr qint64 kFlingStillAfter = 50;

/// How many cards keep their pre-drawn words once they are off screen.
constexpr qsizetype kCardPictureBudget = 300;

/// How far past the drawing the middle of the view may go, in views.
constexpr qreal kRoam = 1.5;

/// `color` with its alpha scaled by `opacity`.
QColor fadedColor(QColor color, qreal opacity)
{
    color.setAlphaF(color.alphaF() * opacity);
    return color;
}

} // namespace

double Glide::valueAt(qint64 now) const
{
    if (m_duration <= 0 || now >= m_start + m_duration)
        return m_to;
    const double s = std::max<double>(0, now - m_start) / m_duration;
    const double eased = s * s * (3 - 2 * s);
    const double shaped = s * s * s - 2 * s * s + s;
    return m_from + (m_to - m_from) * eased + m_startSpeed * m_duration * shaped;
}

double Glide::velocityAt(qint64 now) const
{
    if (m_duration <= 0 || now >= m_start + m_duration)
        return 0;
    const double s = std::max<double>(0, now - m_start) / m_duration;
    return ((m_to - m_from) * (6 * s - 6 * s * s) + m_startSpeed * m_duration * (3 * s * s - 4 * s + 1)) / m_duration;
}

void Glide::retarget(double to, qint64 now, int durationMs)
{
    const double from = valueAt(now);
    const double distance = to - from;
    if (durationMs <= 0 || std::abs(distance) < 1e-9) {
        jump(to);
        return;
    }
    const double speed = velocityAt(now);
    const double gentlest = 2.5 * std::abs(distance) / durationMs;
    const double steepest = 3.0 * std::abs(distance) / durationMs;
    const double carried = speed * distance > 0 ? std::clamp(std::abs(speed), gentlest, steepest) : gentlest;
    m_from = from;
    m_to = to;
    m_startSpeed = distance > 0 ? carried : -carried;
    m_start = now;
    m_duration = durationMs;
}

void Glide::jump(double to)
{
    m_from = to;
    m_to = to;
    m_startSpeed = 0;
    m_duration = 0;
}

bool Glide::moving(qint64 now) const
{
    return m_duration > 0 && now < m_start + m_duration;
}

GraphView::GraphView(QWidget *parent)
    : QWidget(parent)
    , m_frameTimer(new QTimer(this))
{
    m_elapsed.start();
    m_clock = [this] { return m_elapsed.elapsed(); };
    m_frameTimer->setTimerType(Qt::PreciseTimer);
    connect(m_frameTimer, &QTimer::timeout, this, &GraphView::advanceFrame);

    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(core::L(QStringLiteral("graph.canvasName")));
    m_logZoom.jump(0);
    for (Glide &fade : m_detailFade)
        fade.jump(1);

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        clearDrawingCaches();
        refresh();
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
    m_picturedRows.clear();
    m_labelText.clear();
    m_labelRoom = -1;
    m_cardRadius = -1;
    m_gridTileSide = 0;
}

void GraphView::setTags(QHash<QString, QStringList> sets, QList<core::TagDefinition> definitions)
{
    if (sets == m_tagSets && definitions == m_tagDefinitions)
        return;
    m_tagSets = std::move(sets);
    m_tagDefinitions = std::move(definitions);
    conventionsChanged();
}

void GraphView::conventionsChanged()
{
    for (CardText &text : m_cardText) {
        text.ready = false;
        text.picture = QPixmap();
    }
    m_picturedRows.clear();
    update();
}

void GraphView::setTimeline(const core::Timeline &timeline)
{
    const bool sameShape = timeline.rows.size() == m_timeline.rows.size()
        && timeline.columnCount == m_timeline.columnCount;
    m_timeline = timeline;
    m_hoverRow = -1;
    m_hoverOutRow = -1;
    rebuild();
    if (!sameShape && !m_timeline.rows.isEmpty())
        fitNow();
}

void GraphView::rebuild()
{
    m_rowOfSnapshot.clear();
    m_firstGotRow = QList<int>(m_timeline.lanes.size(), -1);
    for (int row = 0; row < m_timeline.rows.size(); ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        if (!entry.isKept)
            m_rowOfSnapshot.insert(entry.snapshot.id, row);
        if (!entry.notGotYet && entry.lane >= 0 && entry.lane < m_firstGotRow.size() && m_firstGotRow[entry.lane] < 0)
            m_firstGotRow[entry.lane] = row;
    }
    clearDrawingCaches();
    const qreal contentWidth = kMargin * 2 + std::max(1, m_timeline.columnCount) * kLaneWidth;
    const qreal contentHeight = kMargin * 2 + std::max(1, int(m_timeline.rows.size())) * kRowHeight;
    m_content = QRectF(0, 0, contentWidth, contentHeight);
    refresh();
}

qreal GraphView::laneCentre(int column) const
{
    return kMargin + column * kLaneWidth + kLaneWidth / 2;
}

QRectF GraphView::cardRect(int row) const
{
    if (row < 0 || row >= m_timeline.rows.size())
        return {};
    const qreal centre = laneCentre(laneAt(m_timeline.rows[row].lane).column);
    const qreal height = hasTagLine(row) ? kCardHeight : kPlainCardHeight;
    return QRectF(centre - kCardWidth / 2, kMargin + row * kRowHeight + (kCardHeight - height) / 2, kCardWidth, height);
}

bool GraphView::hasTagLine(int row) const
{
    const core::TimelineRow &entry = m_timeline.rows[row];
    return !entry.isKept && !m_tagSets.value(entry.snapshot.id).isEmpty();
}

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
    for (const core::TimelineMark &mark : m_timeline.marks) {
        if (!names.contains(mark.name))
            names.append(mark.name);
    }
    return names;
}

QString GraphView::laneNameFor(const QString &version) const
{
    for (const core::TimelineMark &mark : m_timeline.marks) {
        if (mark.name == version && mark.row >= 0 && mark.row < m_timeline.rows.size())
            return laneAt(m_timeline.rows[mark.row].lane).name;
    }
    return version;
}

QColor GraphView::versionColor(const QString &name) const
{
    for (const core::TimelineLane &lane : m_timeline.lanes) {
        if (lane.name == name)
            return Theme::instance().versionColor(lane.colorIndex);
    }
    for (const core::TimelineMark &mark : m_timeline.marks) {
        if (mark.name == name)
            return Theme::instance().versionColor(mark.colorIndex);
    }
    return Theme::instance().color(QStringLiteral("color.text.muted"));
}

qreal GraphView::laneOpacity(int lane) const
{
    const QString &name = laneAt(lane).name;
    const auto under = [this, &name](const QString &focus) {
        return focus.isEmpty() || name == focus || name == laneNameFor(focus) ? 1.0 : 0.0;
    };
    return under(m_previousFocus) * (1 - m_focusBlend) + under(m_focusVersion) * m_focusBlend;
}

void GraphView::setFocusVersion(const QString &name)
{
    const qint64 now = m_clock();
    m_previousFocus = m_focusFade.valueAt(now) < 0.5 ? m_previousFocus : m_focusVersion;
    m_focusVersion = name;
    m_userMoved = m_userMoved || !name.isEmpty();
    m_focusFade.jump(0);
    m_focusFade.retarget(1, now, Motion::duration(QStringLiteral("normal")));
    sample(now);
    wake();
    refresh();
    if (name.isEmpty())
        return;
    for (const core::TimelineLane &lane : std::as_const(m_timeline.lanes)) {
        if (lane.name != name)
            continue;
        const int row = lane.tipRow >= 0 ? lane.tipRow : lane.topRow;
        if (row >= 0) {
            const qreal zoom = std::exp(m_logZoom.target());
            const QRectF card = cardRect(row);
            glideTo(QPointF(card.center().x(), card.top() + height() / (3 * zoom)), zoom,
                    Motion::duration(QStringLiteral("slow")) * 2);
        }
        return;
    }
    for (const core::TimelineMark &mark : std::as_const(m_timeline.marks)) {
        if (mark.name != name || mark.row < 0)
            continue;
        const qreal zoom = std::exp(m_logZoom.target());
        const QRectF card = cardRect(mark.row);
        glideTo(QPointF(card.center().x(), card.top() + height() / (3 * zoom)), zoom, Motion::duration(QStringLiteral("slow")) * 2);
        return;
    }
}

void GraphView::selectSnapshot(const QString &snapshotId)
{
    m_selectedId = snapshotId;
    const auto at = m_rowOfSnapshot.constFind(snapshotId);
    if (at != m_rowOfSnapshot.constEnd()) {
        const QRectF card = cardRect(*at);
        const QRectF seen(canvasAt(QPointF(0, 0)), QSizeF(width(), height()) / m_zoom);
        if (!seen.contains(card))
            glideTo(card.center(), std::exp(m_logZoom.target()), Motion::duration(QStringLiteral("slow")) * 2);
    }
    refresh();
}

void GraphView::setClock(Clock clock)
{
    stopMotion();
    m_focusFade.jump(m_focusFade.target());
    m_hoverIn.jump(m_hoverIn.target());
    m_hoverOut.jump(m_hoverOut.target());
    m_clock = std::move(clock);
    sample(m_clock());
}

QPointF GraphView::canvasAt(const QPointF &viewPos) const
{
    return m_held + (viewPos - m_anchor) / m_zoom;
}

void GraphView::centreOn(const QPointF &canvasPoint)
{
    stopMotion();
    m_userMoved = true;
    m_anchor = QPointF(width() / 2.0, height() / 2.0);
    m_held = canvasPoint;
    m_heldX.jump(canvasPoint.x());
    m_heldY.jump(canvasPoint.y());
    refresh();
}

bool GraphView::isMoving() const
{
    const qint64 now = m_clock();
    for (const Glide &fade : m_detailFade) {
        if (fade.moving(now))
            return true;
    }
    return m_flinging || m_logZoom.moving(now) || m_heldX.moving(now) || m_heldY.moving(now)
        || m_focusFade.moving(now) || m_hoverIn.moving(now) || m_hoverOut.moving(now);
}

qreal GraphView::minZoom() const
{
    if (m_content.isEmpty() || width() <= 0 || height() <= 0)
        return kMinZoom;
    const qreal whole = std::min(width() / m_content.width(), height() / m_content.height());
    return std::clamp(whole * 0.8, kZoomFloor, kMinZoom);
}

void GraphView::sample(qint64 now)
{
    m_zoom = std::exp(m_logZoom.valueAt(now));
    m_zoomMoving = m_logZoom.moving(now);
    if (const int percent = qRound(m_zoom * 100); percent != m_shownPercent) {
        m_shownPercent = percent;
        emit zoomChanged(m_zoom);
    }
    const qreal rowPixels = kRowHeight * m_zoom;
    const std::array<qreal, kDetailCount> measured{m_zoom, rowPixels, rowPixels, m_zoom};
    const std::array<qreal, kDetailCount> needed{kReadableScale, kLabelRowPixels, kDotRowPixels, kGridVisibleScale};
    bool levelChanged = false;
    for (int level = 0; level < kDetailCount; ++level) {
        const bool on = measured[level] >= needed[level] * (m_detailOn[level] ? kDetailHysteresis : 1.0);
        if (on != m_detailOn[level]) {
            m_detailOn[level] = on;
            m_detailFade[level].retarget(on ? 1 : 0, now, Motion::duration(QStringLiteral("normal")));
            levelChanged = true;
        }
        m_detailValue[level] = m_detailFade[level].valueAt(now);
    }
    if (levelChanged)
        wake();
    m_focusBlend = m_focusFade.valueAt(now);
    m_hoverInValue = m_hoverIn.valueAt(now);
    m_hoverOutValue = m_hoverOut.valueAt(now);
    if (!m_flinging) {
        m_held = QPointF(m_heldX.valueAt(now), m_heldY.valueAt(now));
        return;
    }
    const qreal elapsed = qreal(now - m_flingStart);
    const qreal decay = std::exp(-elapsed / kFlingDecay);
    const QPointF travelled = m_flingSpeed * kFlingDecay * (1 - decay);
    m_held = m_flingHeld - travelled / m_zoom;
    if (std::hypot(m_flingSpeed.x(), m_flingSpeed.y()) * decay < kFlingStopSpeed) {
        m_flinging = false;
        m_heldX.jump(m_held.x());
        m_heldY.jump(m_held.y());
    }
}

void GraphView::stopMotion()
{
    sample(m_clock());
    m_flinging = false;
    m_logZoom.jump(std::log(m_zoom));
    m_heldX.jump(m_held.x());
    m_heldY.jump(m_held.y());
}

void GraphView::anchorAt(const QPointF &viewPos)
{
    const qint64 now = m_clock();
    sample(now);
    const QPointF held = canvasAt(viewPos);
    m_flinging = false;
    m_anchor = viewPos;
    m_held = held;
    m_heldX.jump(held.x());
    m_heldY.jump(held.y());
}

void GraphView::zoomBy(qreal factor)
{
    zoomAt(factor, QPointF(width() / 2.0, height() / 2.0));
}

void GraphView::zoomAt(qreal factor, const QPointF &viewPos)
{
    if (factor <= 0)
        return;
    m_userMoved = true;
    anchorAt(viewPos);
    const qreal target = std::clamp(m_logZoom.target() + std::log(factor), std::log(minZoom()), std::log(kMaxZoom));
    m_logZoom.retarget(target, m_clock(), Motion::duration(QStringLiteral("normal")));
    sample(m_clock());
    wake();
    refresh();
}

void GraphView::glideTo(const QPointF &canvasPoint, qreal zoom, int durationMs)
{
    anchorAt(QPointF(width() / 2.0, height() / 2.0));
    const qint64 now = m_clock();
    const qreal target = std::clamp(std::log(zoom), std::log(minZoom()), std::log(kMaxZoom));
    m_logZoom.retarget(target, now, durationMs);
    m_heldX.retarget(canvasPoint.x(), now, durationMs);
    m_heldY.retarget(canvasPoint.y(), now, durationMs);
    sample(now);
    wake();
    refresh();
}

void GraphView::panBy(const QPointF &screenDelta, int durationMs)
{
    const qint64 now = m_clock();
    m_userMoved = true;
    if (m_flinging)
        stopMotion();
    if (durationMs <= 0) {
        sample(now);
        m_held -= screenDelta / m_zoom;
        m_heldX.jump(m_held.x());
        m_heldY.jump(m_held.y());
        clampPosition();
        refresh();
        return;
    }
    const qreal zoom = std::exp(m_logZoom.target());
    m_heldX.retarget(m_heldX.target() - screenDelta.x() / zoom, now, durationMs);
    m_heldY.retarget(m_heldY.target() - screenDelta.y() / zoom, now, durationMs);
    sample(now);
    wake();
    refresh();
}

void GraphView::clampPosition()
{
    if (m_content.isEmpty())
        return;
    const QSizeF view = QSizeF(width(), height()) / m_zoom;
    const QRectF reach = m_content.adjusted(-view.width() * kRoam, -view.height() * kRoam,
                                            view.width() * kRoam, view.height() * kRoam);
    const QPointF centre = canvasAt(QPointF(width() / 2.0, height() / 2.0));
    const QPointF kept(std::clamp(centre.x(), reach.left(), reach.right()),
                       std::clamp(centre.y(), reach.top(), reach.bottom()));
    if (kept == centre)
        return;
    m_held += kept - centre;
    m_flinging = false;
    m_heldX.jump(m_held.x());
    m_heldY.jump(m_held.y());
}

void GraphView::fitNow()
{
    if (m_timeline.rows.isEmpty() || width() <= 0 || height() <= 0)
        return;
    stopMotion();
    const qreal zoom = std::clamp(width() / m_content.width(), minZoom(), 1.0);
    glideTo(QPointF(m_content.center().x(), m_content.top() + height() / (2 * zoom)), zoom, 0);
    m_userMoved = false;
    for (int level = 0; level < kDetailCount; ++level) {
        m_detailFade[level].jump(m_detailOn[level] ? 1 : 0);
        m_detailValue[level] = m_detailOn[level] ? 1 : 0;
    }
}

void GraphView::fitGraph()
{
    if (m_timeline.rows.isEmpty())
        return;
    const qreal zoom = std::clamp(width() / m_content.width(), minZoom(), 1.0);
    glideTo(QPointF(m_content.center().x(), m_content.top() + height() / (2 * zoom)), zoom,
            Motion::duration(QStringLiteral("slow")));
}

void GraphView::setCoveredRect(const QRect &viewRect)
{
    if (viewRect == m_covered)
        return;
    const QRect uncovered = m_covered;
    m_covered = viewRect;
    if (!uncovered.isEmpty())
        update(uncovered);
}

void GraphView::refresh()
{
    if (m_covered.isEmpty()) {
        update();
        return;
    }
    update(QRegion(rect()).subtracted(m_covered));
}

void GraphView::wake()
{
    if (m_frameTimer->isActive() || !isMoving())
        return;
    const qreal refresh = screen() ? screen()->refreshRate() : 60.0;
    m_frameTimer->start(std::max(1, int(1000.0 / std::max<qreal>(refresh, 30.0))));
}

void GraphView::advanceFrame()
{
    sample(m_clock());
    if (m_flinging)
        clampPosition();
    refresh();
    if (!isMoving())
        m_frameTimer->stop();
}

void GraphView::setHoverRow(int row)
{
    if (row == m_hoverRow)
        return;
    const qint64 now = m_clock();
    const int fast = Motion::duration(QStringLiteral("fast"));
    if (m_hoverRow >= 0) {
        m_hoverOutRow = m_hoverRow;
        m_hoverOut.jump(m_hoverIn.valueAt(now));
        m_hoverOut.retarget(0, now, fast);
    }
    m_hoverRow = row;
    m_hoverIn.jump(0);
    if (row >= 0)
        m_hoverIn.retarget(1, now, fast);
    sample(now);
    wake();
    refresh();
}

int GraphView::rowAt(const QPointF &viewPos) const
{
    const QPointF where = canvasAt(viewPos);
    const int row = int(std::floor((where.y() - kMargin) / kRowHeight));
    if (row < 0 || row >= m_timeline.rows.size())
        return -1;
    const QRectF card = cardRect(row);
    if (m_detailOn[kDetailCards])
        return card.contains(where) ? row : -1;
    return std::abs(where.x() - card.center().x()) <= kLaneWidth / 2 ? row : -1;
}

bool GraphView::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (const int row = rowAt(help->pos()); row >= 0) {
            const core::TimelineRow &entry = m_timeline.rows[row];
            const QDateTime now = QDateTime::currentDateTime();
            QString tip = entry.isKept
                ? KeptWorkText::title(entry.kept) + QLatin1Char(0x0a) + KeptWorkText::reason(entry.kept)
                      + QStringLiteral(" · ") + TimelineDelegate::friendlyTime(entry.kept.when, now)
                : core::SnapshotTags::shownTitle(entry.snapshot.subject) + QLatin1Char(0x0a)
                      + core::L(QStringLiteral("history.savedByPersonSnapshot"),
                                {{QStringLiteral("person"), entry.snapshot.authorName},
                                 {QStringLiteral("snapshot"), TimelineDelegate::friendlyTime(entry.snapshot.when, now)}});
            if (entry.notGotYet)
                tip += QLatin1Char(0x0a) + core::L(QStringLiteral("graph.notGotYetTip"));
            QToolTip::showText(help->globalPos(), tip, this);
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        switch (gesture->gestureType()) {
        case Qt::BeginNativeGesture:
            stopMotion();
            return true;
        case Qt::ZoomNativeGesture: {
            m_userMoved = true;
            anchorAt(gesture->position());
            const qreal target = std::clamp(std::log(m_zoom) + std::log1p(gesture->value()),
                                            std::log(minZoom()), std::log(kMaxZoom));
            m_logZoom.jump(target);
            sample(m_clock());
            refresh();
            return true;
        }
        case Qt::SmartZoomNativeGesture:
            fitGraph();
            return true;
        default:
            break;
        }
    }
    return QWidget::event(event);
}

void GraphView::wheelEvent(QWheelEvent *event)
{
    const QPoint pixels = event->pixelDelta();
    const QPoint angle = event->angleDelta();
    const bool touchpad = event->pointingDevice()->type() == QInputDevice::DeviceType::TouchPad
        || !pixels.isNull() || event->phase() != Qt::NoScrollPhase || angle.x() != 0 || angle.y() % kNotch != 0;
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    event->accept();

    if (modifiers.testFlag(Qt::ControlModifier) && touchpad) {
        m_userMoved = true;
        anchorAt(event->position());
        const qreal step = std::log(kNotchZoom) * angle.y() / kNotch;
        m_logZoom.jump(std::clamp(std::log(m_zoom) + step, std::log(minZoom()), std::log(kMaxZoom)));
        sample(m_clock());
        refresh();
        return;
    }
    if (modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier)) {
        const int delta = angle.y() != 0 ? angle.y() : angle.x();
        const QPointF move = modifiers.testFlag(Qt::ShiftModifier) ? QPointF(delta, 0) : QPointF(0, delta);
        panBy(move, Motion::duration(QStringLiteral("normal")));
        return;
    }
    if (touchpad) {
        panBy(pixels.isNull() ? QPointF(angle) * kPixelsPerAngle : QPointF(pixels), 0);
        return;
    }
    if (angle.y() != 0)
        zoomAt(std::pow(kNotchZoom, qreal(angle.y()) / kNotch), event->position());
}

void GraphView::mousePressEvent(QMouseEvent *event)
{
    stopMotion();
    m_pressOnEmpty = false;
    const qint64 now = m_clock();
    const auto startDrag = [this, event, now] {
        m_dragging = true;
        m_dragLast = event->position();
        m_dragTrail = {{now, event->position()}};
        setCursor(Qt::ClosedHandCursor);
    };
    if (event->button() == Qt::MiddleButton) {
        startDrag();
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (const int row = rowAt(event->position()); row >= 0) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        if (entry.isKept) {
            m_selectedId.clear();
            refresh();
            emit keptWorkChosen(entry.kept);
        } else {
            m_selectedId = entry.snapshot.id;
            refresh();
            emit snapshotChosen(entry.snapshot);
        }
        return;
    }
    m_pressOnEmpty = true;
    m_pressPos = event->position();
    startDrag();
}

void GraphView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging) {
        const int row = rowAt(event->position());
        setHoverRow(row);
        setCursor(row >= 0 ? Qt::PointingHandCursor : Qt::OpenHandCursor);
        return;
    }
    const qint64 now = m_clock();
    panBy(event->position() - m_dragLast, 0);
    m_dragLast = event->position();
    m_dragTrail.append({now, event->position()});
    while (m_dragTrail.size() > 2 && now - m_dragTrail.first().first > kFlingSampleWindow)
        m_dragTrail.removeFirst();
    event->accept();
}

void GraphView::mouseReleaseEvent(QMouseEvent *event)
{
    const bool endsDrag = m_dragging
        && (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_pressOnEmpty));
    if (!endsDrag) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
    const qint64 now = m_clock();
    if (Motion::enabled() && m_dragTrail.size() >= 2 && now - m_dragTrail.last().first <= kFlingStillAfter) {
        const auto &[firstTime, firstPos] = m_dragTrail.first();
        const auto &[lastTime, lastPos] = m_dragTrail.last();
        const qint64 span = lastTime - firstTime;
        const QPointF speed = span > 0 ? (lastPos - firstPos) / qreal(span) : QPointF();
        if (std::hypot(speed.x(), speed.y()) >= kFlingStartSpeed) {
            sample(now);
            m_flinging = true;
            m_flingSpeed = speed;
            m_flingHeld = m_held;
            m_flingStart = now;
            wake();
        }
    }
    m_dragTrail.clear();
    if (event->button() == Qt::LeftButton && m_pressOnEmpty
        && (event->position() - m_pressPos).manhattanLength() <= kClickSlop) {
        m_flinging = false;
        m_selectedId.clear();
        refresh();
        emit emptySpaceClicked();
    }
    m_pressOnEmpty = false;
    event->accept();
}

void GraphView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (const int row = rowAt(event->position()); row >= 0 && !m_timeline.rows[row].isKept) {
        emit snapshotOpened(m_timeline.rows[row].snapshot);
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void GraphView::keyPressEvent(QKeyEvent *event)
{
    const int normal = Motion::duration(QStringLiteral("normal"));
    switch (event->key()) {
    case Qt::Key_Left:
        panBy(QPointF(kKeyStep, 0), normal);
        break;
    case Qt::Key_Right:
        panBy(QPointF(-kKeyStep, 0), normal);
        break;
    case Qt::Key_Up:
        panBy(QPointF(0, kKeyStep), normal);
        break;
    case Qt::Key_Down:
        panBy(QPointF(0, -kKeyStep), normal);
        break;
    case Qt::Key_PageUp:
        panBy(QPointF(0, height() * 0.8), normal);
        break;
    case Qt::Key_PageDown:
        panBy(QPointF(0, -height() * 0.8), normal);
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomBy(1.25);
        break;
    case Qt::Key_Minus:
        zoomBy(1 / 1.25);
        break;
    case Qt::Key_Home:
    case Qt::Key_0:
        fitGraph();
        break;
    case Qt::Key_Escape: {
        const qint64 now = m_clock();
        m_flinging = false;
        m_logZoom.jump(m_logZoom.target());
        m_heldX.jump(m_heldX.target());
        m_heldY.jump(m_heldY.target());
        m_focusFade.jump(m_focusFade.target());
        sample(now);
        refresh();
        event->ignore();
        return;
    }
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}

void GraphView::leaveEvent(QEvent *event)
{
    setHoverRow(-1);
    QWidget::leaveEvent(event);
}

void GraphView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (!m_userMoved) {
        fitNow();
    } else if (event->oldSize().isValid()) {
        anchorAt(QPointF(event->oldSize().width() / 2.0, event->oldSize().height() / 2.0));
        m_anchor = QPointF(width() / 2.0, height() / 2.0);
    }
    refresh();
}

void GraphView::focusInEvent(QFocusEvent *event)
{
    m_keyboardFocus = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
    refresh();
    QWidget::focusInEvent(event);
}

void GraphView::focusOutEvent(QFocusEvent *event)
{
    m_keyboardFocus = false;
    refresh();
    QWidget::focusOutEvent(event);
}

void GraphView::paintEvent(QPaintEvent *event)
{
    ++m_frame;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const QRect dirty = event->rect();
    const QRectF visible(canvasAt(dirty.topLeft()), QSizeF(dirty.size()) / m_zoom);
    const QPointF shift = m_anchor - m_held * m_zoom;
    painter.setTransform(QTransform(m_zoom, 0, 0, m_zoom, shift.x(), shift.y()));
    drawCanvas(&painter, visible);

    if (hasFocus() && m_keyboardFocus) {
        painter.resetTransform();
        const int ring = themeSize(QStringLiteral("focusRing"), 2);
        painter.setPen(QPen(themeColor(QStringLiteral("color.focus")), ring));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(rect()).adjusted(ring / 2.0, ring / 2.0, -ring / 2.0, -ring / 2.0));
    }
}

void GraphView::drawCanvas(QPainter *painter, const QRectF &visible)
{
    const Theme &theme = Theme::instance();
    painter->fillRect(visible, theme.color(QStringLiteral("color.bg.canvas")));
    drawGrid(painter, visible, m_detailValue[kDetailGrid]);
    if (m_timeline.rows.isEmpty())
        return;

    const qreal pixel = std::max(1.0, 1.0 / m_zoom);
    const qreal cardOpacity = m_detailValue[kDetailCards];
    const qreal dotOpacity = (1 - cardOpacity) * m_detailValue[kDetailDots];
    const qreal labelOpacity = (1 - cardOpacity) * m_detailValue[kDetailLabels];
    const qreal arrowOpacity = m_detailValue[kDetailDots];

    const int firstRow = std::max(0, int((visible.top() - kMargin) / kRowHeight) - 1);
    const int lastRow = std::min(int(m_timeline.rows.size()) - 1, int((visible.bottom() - kMargin) / kRowHeight) + 1);

    for (int laneIndex = 0; laneIndex < m_timeline.lanes.size(); ++laneIndex) {
        const core::TimelineLane &lane = m_timeline.lanes[laneIndex];
        if (lane.topRow < 0 || lane.bottomRow < 0)
            continue;
        const qreal x = laneCentre(lane.column);
        const qreal top = kMargin + lane.topRow * kRowHeight + kCardHeight / 2;
        const qreal bottom = kMargin + lane.bottomRow * kRowHeight + kCardHeight / 2;
        if (bottom < visible.top() || top > visible.bottom())
            continue;
        const qreal opacity = kFadedOpacity + (1 - kFadedOpacity) * laneOpacity(laneIndex);
        QPen pen(fadedColor(theme.versionColor(lane.colorIndex), opacity), (lane.isCurrent ? 3.0 : 2.0) * pixel);
        const int gotRow = m_firstGotRow.value(laneIndex, -1);
        const qreal solidTop = gotRow < 0 ? bottom : std::max(top, kMargin + gotRow * kRowHeight + kCardHeight / 2);
        if (solidTop > top) {
            // The part only online, dashed: what Sync would bring in.
            QPen dashed = pen;
            dashed.setStyle(Qt::DashLine);
            painter->setPen(dashed);
            painter->drawLine(QPointF(x, std::max(top, visible.top() - kRowHeight)),
                              QPointF(x, std::min(solidTop, visible.bottom() + kRowHeight)));
        }
        if (bottom > solidTop) {
            painter->setPen(pen);
            painter->drawLine(QPointF(x, std::max(solidTop, visible.top() - kRowHeight)),
                              QPointF(x, std::min(bottom, visible.bottom() + kRowHeight)));
        }
    }

    if (arrowOpacity > 0) {
        painter->setOpacity(arrowOpacity);
        painter->setBrush(Qt::NoBrush);
        for (const core::TimelineArrow &arrow : m_timeline.arrows) {
            const qreal y = kMargin + arrow.row * kRowHeight + kCardHeight / 2;
            if (y < visible.top() - kRowHeight || y > visible.bottom() + kRowHeight)
                continue;
            const int sourceLane = arrow.kind == core::TimelineArrow::Kind::Started ? arrow.toLane : arrow.fromLane;
            const qreal bright = std::max(laneOpacity(arrow.fromLane), laneOpacity(arrow.toLane));
            const QColor color = fadedColor(theme.versionColor(laneAt(sourceLane).colorIndex),
                                            kFadedOpacity + (1 - kFadedOpacity) * bright);
            painter->setPen(QPen(color, 2.0 * pixel, Qt::SolidLine, Qt::RoundCap));
            const qreal fromX = laneCentre(laneAt(arrow.fromLane).column);
            const qreal toX = laneCentre(laneAt(arrow.toLane).column);
            QPainterPath path;
            path.moveTo(fromX, y);
            path.cubicTo((fromX + toX) / 2, y, (fromX + toX) / 2, y, toX, y);
            painter->drawPath(path);
            const qreal direction = toX > fromX ? -1.0 : 1.0;
            painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7 * pixel, y - 5 * pixel));
            painter->drawLine(QPointF(toX, y), QPointF(toX + direction * 7 * pixel, y + 5 * pixel));
        }
        painter->setOpacity(1.0);
    }

    if (dotOpacity > 0)
        drawDots(painter, firstRow, lastRow, dotOpacity, labelOpacity);
    if (cardOpacity > 0)
        drawCards(painter, firstRow, lastRow, cardOpacity);
}

void GraphView::drawDots(QPainter *painter, int firstRow, int lastRow, qreal dotOpacity, qreal labelOpacity)
{
    const Theme &theme = Theme::instance();
    const qreal rowPixels = kRowHeight * m_zoom;
    const QTransform toScreen = painter->worldTransform();
    painter->save();
    painter->resetTransform();
    const qreal radius = std::clamp(rowPixels * 0.3, 1.5, 5.0);
    const QFont labelFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics labelMetrics(labelFont);
    painter->setFont(labelFont);
    const qreal laneRoom = kLaneWidth * m_zoom - radius * 2 - 10;
    const int room = int(laneRoom) / 8 * 8;
    if (room != m_labelRoom) {
        m_labelRoom = room;
        m_labelText = QList<QString>(m_timeline.rows.size());
    }
    const QColor ink = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    const QColor keptColor = theme.color(QStringLiteral("color.keptWork"));
    for (int row = firstRow; row <= lastRow; ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        const qreal bright = laneOpacity(entry.lane);
        const QColor base = entry.isKept ? keptColor : theme.versionColor(laneAt(entry.lane).colorIndex);
        const QColor color = fadedColor(base, kFadedOpacity + (1 - kFadedOpacity) * bright);
        const qreal hover = row == m_hoverRow ? m_hoverInValue : row == m_hoverOutRow ? m_hoverOutValue : 0;
        const QRectF card = cardRect(row);
        const QPointF centre = toScreen.map(card.center());
        const bool chosen = !entry.isKept && entry.snapshot.id == m_selectedId;
        const qreal dot = radius + hover * 1.5;
        painter->setOpacity(dotOpacity);
        if (entry.notGotYet) {
            painter->setPen(QPen(color, 1.5));
            painter->setBrush(theme.color(QStringLiteral("color.bg.canvas")));
        } else {
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
        }
        painter->drawEllipse(centre, dot, dot);
        if (chosen || row == m_timeline.headRow) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(chosen ? ink : color, 1.5));
            painter->drawEllipse(centre, dot + 3, dot + 3);
        }
        if (labelOpacity <= 0 || laneRoom < 40)
            continue;
        QString &label = m_labelText[row];
        if (label.isNull()) {
            const QString title = entry.isKept ? KeptWorkText::title(entry.kept) : core::SnapshotTags::shownTitle(entry.snapshot.subject);
            label = labelMetrics.elidedText(title, Qt::ElideRight, m_labelRoom);
            if (label.isNull())
                label = QStringLiteral("");
        }
        painter->setOpacity(labelOpacity);
        const QColor text = chosen ? ink : Motion::mix(muted, ink, hover);
        painter->setPen(fadedColor(text, 0.6 + 0.4 * bright));
        painter->drawText(QRectF(centre.x() + radius + 8, centre.y() - rowPixels / 2, laneRoom, rowPixels),
                          Qt::AlignLeft | Qt::AlignVCenter, label);
    }
    painter->restore();
}

void GraphView::drawCards(QPainter *painter, int firstRow, int lastRow, qreal opacity)
{
    const Theme &theme = Theme::instance();
    const qreal radius = theme.radius(QStringLiteral("md"));
    if (m_cardRadius != radius) {
        m_cardRadius = radius;
        QPainterPath strip;
        strip.addRect(QRectF(0, 0, kCardWidth, kCardBarHeight));
        for (int tagged = 0; tagged < 2; ++tagged) {
            m_cardBody[tagged] = QPainterPath();
            m_cardBody[tagged].addRoundedRect(QRectF(0, 0, kCardWidth, tagged ? kCardHeight : kPlainCardHeight), radius, radius);
            m_cardBar[tagged] = m_cardBody[tagged].intersected(strip);
        }
    }
    const QColor ink = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    const QColor raised = theme.color(QStringLiteral("color.bg.card"));
    const QColor hovered = theme.color(QStringLiteral("color.bg.cardHover"));
    const QColor selectedFill = theme.color(QStringLiteral("color.bg.selected"));
    const QColor selectedEdge = theme.color(QStringLiteral("color.line.selected"));
    const QColor outline = theme.color(QStringLiteral("color.line.subtle"));
    const QColor keptColor = theme.color(QStringLiteral("color.keptWork"));
    const qreal notGotYet = theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55);
    // One step below the rail's titles: a card is narrow, and a bigger title is cut off after a few words.
    QFont titleFont = themeFont(QStringLiteral("sm"));
    titleFont.setBold(true);
    const QFontMetrics titleMetrics(titleFont);
    const QFont smallFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics smallMetrics(smallFont);
    const QRectF textArea = QRectF(0, 0, kCardWidth, kCardHeight).adjusted(12, 10, -10, -6);
    const QRectF plainTextArea = QRectF(0, 0, kCardWidth, kPlainCardHeight).adjusted(12, 10, -10, -6);
    const QDateTime today = QDateTime::currentDateTime();
    const qreal deviceScale = m_zoom * painter->device()->devicePixelRatioF();
    const qreal scale = m_zoomMoving ? std::pow(2.0, std::ceil(std::log2(deviceScale) * 4) / 4) : deviceScale;
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    for (int row = firstRow; row <= lastRow; ++row) {
        const core::TimelineRow &entry = m_timeline.rows[row];
        const QColor laneColor = entry.isKept ? keptColor : theme.versionColor(laneAt(entry.lane).colorIndex);
        const QRectF card = cardRect(row);
        const QString when = TimelineDelegate::friendlyTime(entry.isKept ? entry.kept.when : entry.snapshot.when, today);
        const int whenWidth = smallMetrics.horizontalAdvance(when) + 8;
        CardText &text = m_cardText[row];
        if (!text.ready) {
            const QString title = entry.isKept ? KeptWorkText::title(entry.kept) : core::SnapshotTags::shownTitle(entry.snapshot.subject);
            const QString who = entry.isKept ? KeptWorkText::reason(entry.kept) : entry.snapshot.authorName;
            text.word.clear();
            text.tags.clear();
            if (!entry.isKept) {
                if (const core::SnapshotTag *convention = core::SnapshotTags::find(core::SnapshotTags::parse(entry.snapshot.subject).tag)) {
                    text.word = TagLook::name(*convention) + QStringLiteral(": ");
                    text.wordColor = TagLook::color(*convention);
                }
                for (const QString &id : m_tagSets.value(entry.snapshot.id)) {
                    for (const core::TagDefinition &tag : std::as_const(m_tagDefinitions)) {
                        if (tag.id == id)
                            text.tags.append(tag);
                    }
                }
            }
            const int wordWidth = text.word.isEmpty() ? 0 : fittingWidth(titleFont, text.word);
            text.title = titleMetrics.elidedText(title, Qt::ElideRight, int(textArea.width()) - wordWidth);
            text.who = smallMetrics.elidedText(who, Qt::ElideRight, int(textArea.width()) - whenWidth - 24);
            text.ready = true;
        }
        const qreal hover = row == m_hoverRow ? m_hoverInValue : row == m_hoverOutRow ? m_hoverOutValue : 0;
        const bool chosen = !entry.isKept && entry.snapshot.id == m_selectedId;
        const int tagged = card.height() > kPlainCardHeight ? 1 : 0;
        const QRectF &area = tagged ? textArea : plainTextArea;

        const qreal cardOpacity = opacity * (kFadedCardOpacity + (1 - kFadedCardOpacity) * laneOpacity(entry.lane));
        painter->translate(card.topLeft());
        // Not got yet: the card's fill and bar fade and its outline is dashed; the words stay readable.
        painter->setOpacity(entry.notGotYet && !chosen ? cardOpacity * notGotYet : cardOpacity);
        painter->fillPath(m_cardBody[tagged], chosen ? selectedFill : Motion::mix(raised, hovered, hover));
        painter->fillPath(m_cardBar[tagged], laneColor);
        painter->setOpacity(cardOpacity);
        painter->setBrush(Qt::NoBrush);
        QPen edge(chosen ? selectedEdge : Motion::mix(entry.notGotYet ? muted : outline, laneColor, hover * 0.6), chosen ? 2.0 : 1.0);
        if (entry.notGotYet)
            edge.setStyle(Qt::DashLine);
        painter->setPen(edge);
        painter->drawPath(m_cardBody[tagged]);

        if (text.picture.isNull() || text.pictureScale != scale || text.pictureWhen != when) {
            if (text.picture.isNull())
                m_picturedRows.append(row);
            const QSize pixels(int(std::ceil(kCardWidth * scale)), int(std::ceil(card.height() * scale)));
            if (text.picture.size() != pixels)
                text.picture = QPixmap(pixels);
            text.picture.fill(Qt::transparent);
            QPainter words(&text.picture);
            words.setRenderHint(QPainter::TextAntialiasing, true);
            words.scale(scale, scale);
            const qreal line = area.height() / (tagged ? 3 : 2);
            QRectF titleRect(area.left(), area.top(), area.width(), line);
            words.setFont(titleFont);
            if (!text.word.isEmpty()) {
                words.setPen(text.wordColor);
                words.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, text.word);
                titleRect.setLeft(titleRect.left() + fittingWidth(titleFont, text.word));
            }
            words.setPen(ink);
            words.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, text.title);
            qreal chipX = area.left();
            for (const core::TagDefinition &tag : std::as_const(text.tags)) {
                const QSizeF chip = tagChipSize(tag.name, smallFont);
                if (chipX + chip.width() > area.right())
                    break;
                paintTagChip(words, QRectF(chipX, area.top() + line + (line - chip.height()) / 2, chip.width(), chip.height()),
                             tag.name, smallFont, TagLook::resolve(tag.color));
                chipX += chip.width() + 4;
            }
            words.setFont(smallFont);
            words.setPen(muted);
            const QRectF detailRect(area.left(), area.bottom() - line, area.width(), line);
            words.drawText(detailRect.adjusted(0, 0, -whenWidth, 0), Qt::AlignLeft | Qt::AlignVCenter, text.who);
            words.drawText(detailRect, Qt::AlignRight | Qt::AlignVCenter, when);
            words.end();
            text.pictureScale = scale;
            text.pictureWhen = when;
        }
        text.pictureFrame = m_frame;
        painter->drawPixmap(QRectF(0, 0, text.picture.width() / scale, text.picture.height() / scale), text.picture,
                            QRectF(text.picture.rect()));

        drawVersionFlags(painter, row, smallFont);
        if (row == m_timeline.headRow) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(laneColor);
            painter->drawEllipse(QPointF(-12, card.height() / 2), kDotRadius, kDotRadius);
        }
        painter->translate(-card.topLeft());
    }
    painter->setOpacity(1.0);
    if (m_picturedRows.size() > kCardPictureBudget) {
        m_picturedRows.removeIf([this](int row) {
            CardText &text = m_cardText[row];
            if (text.pictureFrame == m_frame)
                return false;
            text.picture = QPixmap();
            return true;
        });
    }
}

void GraphView::drawVersionFlags(QPainter *painter, int row, const QFont &font)
{
    QList<std::pair<QString, int>> flags;
    for (const core::TimelineMark &mark : std::as_const(m_timeline.marks)) {
        if (mark.row == row)
            flags.emplaceBack(mark.name, mark.colorIndex);
    }
    if (flags.isEmpty())
        return;
    const core::TimelineLane &owner = laneAt(m_timeline.rows[row].lane);
    if (owner.fromVersion && owner.tipRow == row)
        flags.prepend({owner.name, owner.colorIndex});
    qreal right = kCardWidth;
    for (auto it = flags.crbegin(); it != flags.crend(); ++it) {
        const QSizeF chip = tagChipSize(it->first, font);
        right -= chip.width();
        paintTagChip(*painter, QRectF(right, -chip.height() - 4, chip.width(), chip.height()), it->first, font,
                     Theme::instance().versionColor(it->second));
        right -= 4;
    }
}

void GraphView::drawGrid(QPainter *painter, const QRectF &visible, qreal opacity)
{
    if (opacity <= 0)
        return;
    const qreal dpr = devicePixelRatioF();
    const int side = std::max(4, int(std::lround(kGridStep * m_zoom * dpr)));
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
    const QPointF origin = painter->worldTransform().map(QPointF(0, 0));
    const qreal cell = kGridStep * m_zoom;
    const qreal tileCell = side / dpr;
    painter->save();
    const QRectF target = painter->worldTransform().mapRect(visible);
    painter->resetTransform();
    painter->setOpacity(opacity);
    QBrush brush(m_gridTile);
    QTransform place = QTransform::fromTranslate(std::fmod(origin.x() - cell / 2, cell), std::fmod(origin.y() - cell / 2, cell));
    place.scale(cell / tileCell, cell / tileCell);
    brush.setTransform(place);
    painter->fillRect(target, brush);
    painter->restore();
}

} // namespace gitease::ui
