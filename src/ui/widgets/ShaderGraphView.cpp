#include "ui/widgets/ShaderGraphView.h"

#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

constexpr qreal kMaxZoom = 3.0;
constexpr qreal kNotchZoom = 1.2;  ///< one wheel notch
constexpr int kNotch = 120;
constexpr qreal kPortsShownFrom = 0.45; ///< below this zoom ports have no names
constexpr qreal kTitlesShownFrom = 0.2;
constexpr qreal kPinRadius = 4.5;
constexpr qreal kGridStep = 40;
constexpr qreal kDragStart = 4;    ///< pixels a press moves before it pans

/// Changes view: what did not change steps back this much.
constexpr qreal kUnchangedOpacity = 0.55;
constexpr qreal kRemovedOpacity = 0.5;

/// A colour from the theme with `alpha` (0..1).
QColor themeColorAlpha(const QString &token, qreal alpha)
{
    QColor color = themeColor(token);
    color.setAlphaF(float(alpha));
    return color;
}

/// The words for a space a mesh value is in (Unity's CoordinateSpace).
QString spaceWord(int space)
{
    switch (space) {
    case 0:
        return core::L(QStringLiteral("shaderGraph.space.object"));
    case 1:
        return core::L(QStringLiteral("shaderGraph.space.view"));
    case 2:
        return core::L(QStringLiteral("shaderGraph.space.world"));
    case 3:
        return core::L(QStringLiteral("shaderGraph.space.tangent"));
    case 4:
        return core::L(QStringLiteral("shaderGraph.space.absoluteWorld"));
    default:
        return {};
    }
}

/// What Unity fills into an unconnected input with a binding: "Object Space", "UV0".
QString bindingWords(const QString &binding, int space)
{
    if (binding == QLatin1StringView("uv"))
        return core::L(QStringLiteral("shaderGraph.binding.uv"), {{QStringLiteral("channel"), std::max(space, 0)}});
    if (binding == QLatin1StringView("screenPosition"))
        return core::L(QStringLiteral("shaderGraph.binding.screenPosition"));
    if (binding == QLatin1StringView("vertexColor"))
        return core::L(QStringLiteral("shaderGraph.binding.vertexColor"));
    const QString word = spaceWord(space);
    return word.isEmpty() ? QString() : core::L(QStringLiteral("shaderGraph.binding.space"), {{QStringLiteral("space"), word}});
}

/// A colour from 0..1 numbers (r, g, b[, a]).
QColor colourOf(const QList<double> &numbers)
{
    const auto part = [&](qsizetype i, double fallback) { return std::clamp(i < numbers.size() ? numbers.at(i) : fallback, 0.0, 1.0); };
    return QColor::fromRgbF(float(part(0, 0)), float(part(1, 0)), float(part(2, 0)), float(part(3, 1)));
}

/// The wire between two pins: out to the right, in from the left.
QPainterPath wirePath(const QPointF &from, const QPointF &to)
{
    const qreal pull = std::max(40.0, std::abs(to.x() - from.x()) / 2);
    QPainterPath path(from);
    path.cubicTo(from + QPointF(pull, 0), to - QPointF(pull, 0), to);
    return path;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The canvas

ShaderGraphCanvas::ShaderGraphCanvas(QWidget *parent)
    : QWidget(parent)
    , m_frame(new QTimer(this))
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_AcceptTouchEvents, false);
    setAccessibleName(core::L(QStringLiteral("shaderGraph.canvasName")));
    setAccessibleDescription(core::L(QStringLiteral("shaderGraph.howToMove")));
    setMinimumHeight(themeSize(QStringLiteral("shaderGraph.canvasMinHeight"), 220));
    m_clock.start();
    m_frame->setTimerType(Qt::PreciseTimer);
    m_frame->setInterval(8);
    connect(m_frame, &QTimer::timeout, this, &ShaderGraphCanvas::step);
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        layOut();
        update();
    });
}

void ShaderGraphCanvas::setGraph(const core::ShaderGraph &graph, const core::ShaderGraphChanges *changes,
                                 const core::ShaderGraph *before, bool keepView)
{
    m_graph = graph;
    m_changes = changes ? std::optional(*changes) : std::nullopt;
    m_before = before ? std::optional(*before) : std::nullopt;
    m_wired.clear();
    for (const core::ShaderGraphEdge &edge : m_graph.edges) {
        m_wired.insert({edge.fromNode, edge.fromPort});
        m_wired.insert({edge.toNode, edge.toPort});
    }
    if (!m_graph.nodeIndex.contains(m_chosen))
        m_chosen.clear();
    layOut();
    if (!keepView || m_fitted)
        fit(false);
    update();
}

void ShaderGraphCanvas::setAssets(const QHash<QString, QString> &assets)
{
    m_assets = assets;
    update();
}

void ShaderGraphCanvas::choose(const QString &id, bool reveal)
{
    m_chosen = m_layout.nodes.contains(id) ? id : QString();
    if (reveal && !m_chosen.isEmpty()) {
        const QRectF box = m_layout.nodes.value(m_chosen);
        const QRectF room = QRectF(rect()).adjusted(40, 40, -40, -40);
        const qreal fits = std::min(room.width() / box.width(), room.height() / box.height());
        glideTo(box.center(), std::clamp(std::max(m_zoom, 0.8), minZoom(), std::min(fits, kMaxZoom)));
    }
    update();
}

void ShaderGraphCanvas::setZoom(qreal zoom)
{
    if (zoom <= 0) {
        fit(true);
        return;
    }
    zoomAt(zoom / m_zoom, QPointF(width() / 2.0, height() / 2.0));
}

core::ShaderGraphMetrics ShaderGraphCanvas::metrics() const
{
    core::ShaderGraphMetrics m;
    const QFontMetricsF title(themeFont(QStringLiteral("md")));
    const QFontMetricsF port(themeFont(QStringLiteral("sm")));
    m.header = std::ceil(title.height()) + themeSpace(QStringLiteral("md"));
    m.row = std::ceil(port.height()) + themeSpace(QStringLiteral("sm"));
    m.padding = themeSpace(QStringLiteral("sm"));
    m.block = std::ceil(port.height()) + themeSpace(QStringLiteral("md"));
    m.stackHeader = m.header;
    m.groupHeader = std::ceil(QFontMetricsF(themeFont(QStringLiteral("lg"))).height()) + themeSpace(QStringLiteral("md"));
    return m;
}

void ShaderGraphCanvas::layOut()
{
    const QFont titleFont = themeFont(QStringLiteral("md"));
    const QFont portFont = themeFont(QStringLiteral("sm"));
    const QFont groupFont = themeFont(QStringLiteral("lg"));
    // One measure for titles, ports and group titles alike: the widest of the fonts that may draw it.
    const auto measure = [&](const QString &text) {
        return qreal(std::max({fittingWidth(titleFont, text), fittingWidth(portFont, text), fittingWidth(groupFont, text)}));
    };
    const core::ShaderGraphMetrics sizes = metrics();
    m_layout = core::ShaderGraphs::layOut(m_graph, sizes, measure);
    m_beforeLayout = m_before ? core::ShaderGraphs::layOut(*m_before, sizes, measure) : core::ShaderGraphLayout();
}

QPointF ShaderGraphCanvas::canvasAt(const QPointF &viewPos) const
{
    return m_held + (viewPos - m_anchor) / m_zoom;
}

QPointF ShaderGraphCanvas::viewAt(const QPointF &canvasPos) const
{
    return m_anchor + (canvasPos - m_held) * m_zoom;
}

QString ShaderGraphCanvas::nodeAt(const QPointF &viewPos) const
{
    const QPointF where = canvasAt(viewPos);
    // The last drawn is on top: nodes over the stacks.
    for (qsizetype i = m_graph.nodes.size() - 1; i >= 0; --i) {
        const core::ShaderGraphNode &node = m_graph.nodes.at(i);
        if (!node.context.isEmpty())
            continue;
        if (m_layout.nodes.value(node.id).contains(where))
            return node.id;
    }
    for (const core::ShaderGraphNode &node : m_graph.nodes) {
        if (!node.context.isEmpty() && m_layout.nodes.value(node.id).contains(where))
            return node.id;
    }
    return {};
}

void ShaderGraphCanvas::anchorAt(const QPointF &viewPos)
{
    m_held = canvasAt(viewPos);
    m_anchor = viewPos;
    m_heldX.jump(m_held.x());
    m_heldY.jump(m_held.y());
}

void ShaderGraphCanvas::zoomAt(qreal factor, const QPointF &viewPos)
{
    m_fitted = false;
    const qint64 now = m_clock.elapsed();
    const qreal from = m_logZoom.moving(now) ? m_logZoom.target() : std::log(m_zoom);
    step(); // settle m_zoom and m_held at this moment before moving the anchor
    anchorAt(viewPos);
    const qreal target = std::clamp(from + std::log(factor), std::log(minZoom()), std::log(kMaxZoom));
    m_logZoom.jump(std::log(m_zoom));
    m_logZoom.retarget(target, now, Motion::duration(QStringLiteral("normal")));
    m_frame->start();
    step();
}

void ShaderGraphCanvas::glideTo(const QPointF &canvasPoint, qreal zoom)
{
    const qint64 now = m_clock.elapsed();
    anchorAt(QPointF(width() / 2.0, height() / 2.0));
    const int duration = Motion::duration(QStringLiteral("slow"));
    m_heldX.retarget(canvasPoint.x(), now, duration);
    m_heldY.retarget(canvasPoint.y(), now, duration);
    m_logZoom.jump(std::log(m_zoom));
    m_logZoom.retarget(std::log(zoom), now, duration);
    m_frame->start();
    step();
}

void ShaderGraphCanvas::panBy(const QPointF &delta)
{
    m_fitted = false;
    m_held -= delta / m_zoom;
    m_heldX.jump(m_held.x());
    m_heldY.jump(m_held.y());
    update();
}

void ShaderGraphCanvas::fit(bool animate)
{
    const QRectF bounds = m_layout.bounds.isEmpty() ? QRectF(0, 0, 100, 100) : m_layout.bounds;
    const qreal margin = themeSpace(QStringLiteral("xl"));
    const qreal across = std::max(1.0, width() - 2 * margin);
    const qreal down = std::max(1.0, height() - 2 * margin);
    const qreal zoom = std::clamp(std::min({across / bounds.width(), down / bounds.height(), 1.0}), 0.02, kMaxZoom);
    if (animate) {
        glideTo(bounds.center(), zoom);
    } else {
        m_anchor = QPointF(width() / 2.0, height() / 2.0);
        m_held = bounds.center();
        m_zoom = zoom;
        m_heldX.jump(m_held.x());
        m_heldY.jump(m_held.y());
        m_logZoom.jump(std::log(zoom));
        emit zoomChanged();
    }
    m_fitted = true;
}

void ShaderGraphCanvas::step()
{
    const qint64 now = m_clock.elapsed();
    const qreal zoom = std::exp(m_logZoom.valueAt(now));
    m_held = QPointF(m_heldX.valueAt(now), m_heldY.valueAt(now));
    const bool changed = !qFuzzyCompare(zoom, m_zoom);
    m_zoom = zoom;
    if (!m_logZoom.moving(now) && !m_heldX.moving(now) && !m_heldY.moving(now))
        m_frame->stop();
    if (changed)
        emit zoomChanged();
    update();
}

qreal ShaderGraphCanvas::minZoom() const
{
    const QRectF bounds = m_layout.bounds;
    if (bounds.isEmpty())
        return 0.1;
    // Far enough out to see all of it with room around, but never smaller than a speck.
    return std::clamp(std::min(width() / bounds.width(), height() / bounds.height()) * 0.5, 0.02, 0.5);
}

core::ShaderGraphChange ShaderGraphCanvas::changeOf(const QString &id) const
{
    if (!m_changes)
        return core::ShaderGraphChange::Same;
    const auto it = m_changes->nodes.constFind(id);
    return it == m_changes->nodes.cend() ? core::ShaderGraphChange::Same : it->change;
}

QString ShaderGraphCanvas::changeToken(core::ShaderGraphChange change)
{
    switch (change) {
    case core::ShaderGraphChange::Added:
        return QStringLiteral("color.state.added");
    case core::ShaderGraphChange::Removed:
        return QStringLiteral("color.state.deleted");
    case core::ShaderGraphChange::Changed:
        return QStringLiteral("color.state.modified");
    case core::ShaderGraphChange::Moved:
        return QStringLiteral("color.state.renamed");
    case core::ShaderGraphChange::Same:
        break;
    }
    return QStringLiteral("color.line.subtle");
}

QString ShaderGraphCanvas::changeWord(core::ShaderGraphChange change)
{
    switch (change) {
    case core::ShaderGraphChange::Added:
        return core::L(QStringLiteral("shaderGraph.badge.added"));
    case core::ShaderGraphChange::Removed:
        return core::L(QStringLiteral("shaderGraph.badge.removed"));
    case core::ShaderGraphChange::Changed:
        return core::L(QStringLiteral("shaderGraph.badge.changed"));
    case core::ShaderGraphChange::Moved:
        return core::L(QStringLiteral("shaderGraph.badge.moved"));
    case core::ShaderGraphChange::Same:
        break;
    }
    return {};
}

QString ShaderGraphCanvas::portToken(core::ShaderValueType type)
{
    using T = core::ShaderValueType;
    switch (type) {
    case T::Float:
    case T::Dynamic:
        return QStringLiteral("color.shader.float");
    case T::Vector2:
        return QStringLiteral("color.shader.vector2");
    case T::Vector3:
        return QStringLiteral("color.shader.vector3");
    case T::Vector4:
        return QStringLiteral("color.shader.vector4");
    case T::Boolean:
        return QStringLiteral("color.shader.boolean");
    case T::Matrix:
        return QStringLiteral("color.shader.matrix");
    case T::Texture:
        return QStringLiteral("color.shader.texture");
    case T::Sampler:
        return QStringLiteral("color.shader.sampler");
    case T::Gradient:
        return QStringLiteral("color.shader.gradient");
    case T::Other:
        break;
    }
    return QStringLiteral("color.shader.other");
}

QString ShaderGraphCanvas::inlineValue(const core::ShaderGraphPort &port) const
{
    if (!port.binding.isEmpty())
        return bindingWords(port.binding, port.bindingSpace);
    if (port.type == core::ShaderValueType::Texture) {
        if (port.textureGuid.isEmpty())
            return core::L(QStringLiteral("shaderGraph.noTexture"));
        const QString file = m_assets.value(port.textureGuid.toLower());
        return file.isEmpty() ? core::L(QStringLiteral("shaderGraph.someTexture")) : QFileInfo(file).completeBaseName();
    }
    if (port.value.isEmpty() || port.isColor)
        return {};
    // A dynamic port shows its first number, as Unity does until a wire decides its size.
    QList<double> shown = port.value;
    if (port.type == core::ShaderValueType::Dynamic)
        shown.resize(1);
    if (port.type == core::ShaderValueType::Boolean)
        return core::L(shown.value(0) != 0 ? QStringLiteral("shaderGraph.on") : QStringLiteral("shaderGraph.off"));
    return core::ShaderGraphs::numbersText(shown);
}

void ShaderGraphCanvas::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), themeColor(QStringLiteral("color.bg.canvas")));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.translate(m_anchor);
    painter.scale(m_zoom, m_zoom);
    painter.translate(-m_held);
    const QRectF visible(canvasAt(QPointF(0, 0)), canvasAt(QPointF(width(), height())));
    paintGrid(painter, visible);
    paintGroups(painter, visible);
    paintNotes(painter, visible);
    paintStacks(painter, visible);
    paintEdges(painter, visible);
    paintNodes(painter, visible);
}

void ShaderGraphCanvas::paintGrid(QPainter &painter, const QRectF &visible)
{
    if (m_zoom < 0.35)
        return;
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(QStringLiteral("color.line.subtle")));
    const qreal dot = 1.2 / m_zoom;
    for (qreal x = std::floor(visible.left() / kGridStep) * kGridStep; x <= visible.right(); x += kGridStep) {
        for (qreal y = std::floor(visible.top() / kGridStep) * kGridStep; y <= visible.bottom(); y += kGridStep)
            painter.drawEllipse(QPointF(x, y), dot, dot);
    }
}

void ShaderGraphCanvas::paintGroups(QPainter &painter, const QRectF &visible)
{
    const qreal radius = themeRadius(QStringLiteral("md"));
    const QFont font = themeFont(QStringLiteral("lg"));
    const qreal inset = themeSpace(QStringLiteral("md"));
    for (const core::ShaderGraphGroup &group : m_graph.groups) {
        const QRectF box = m_layout.groups.value(group.id);
        if (!box.intersects(visible))
            continue;
        const bool retitled = m_changes && m_changes->groupsRetitled.contains(group.id);
        painter.setPen(QPen(themeColor(retitled ? changeToken(core::ShaderGraphChange::Changed) : QStringLiteral("color.line.subtle")),
                            retitled ? 2 : 1));
        painter.setBrush(themeColorAlpha(QStringLiteral("color.bg.panel"), 0.6));
        painter.drawRoundedRect(box, radius, radius);
        if (m_zoom < kTitlesShownFrom)
            continue;
        painter.setFont(font);
        painter.setPen(themeColor(QStringLiteral("color.text.primary")));
        const QRectF titleBox(box.left() + inset, box.top(), box.width() - 2 * inset, QFontMetricsF(font).height() + inset);
        painter.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetricsF(font).elidedText(group.title, Qt::ElideRight, titleBox.width()));
    }
}

void ShaderGraphCanvas::paintNotes(QPainter &painter, const QRectF &visible)
{
    const qreal radius = themeRadius(QStringLiteral("md"));
    const qreal inset = themeSpace(QStringLiteral("sm"));
    const QFont titleFont = themeFont(QStringLiteral("md"));
    const QFont textFont = themeFont(QStringLiteral("sm"));
    for (const core::ShaderGraphNote &note : m_graph.notes) {
        const QRectF box = m_layout.notes.value(note.id);
        if (!box.intersects(visible))
            continue;
        const core::ShaderGraphChange change = m_changes && m_changes->notes.contains(note.id) ? m_changes->notes.value(note.id).change
                                                                                              : core::ShaderGraphChange::Same;
        painter.setOpacity(m_changes && change == core::ShaderGraphChange::Same ? kUnchangedOpacity
                           : change == core::ShaderGraphChange::Removed       ? kRemovedOpacity
                                                                              : 1.0);
        QPen outline(themeColor(change == core::ShaderGraphChange::Same ? QStringLiteral("color.line.subtle") : changeToken(change)),
                     change == core::ShaderGraphChange::Same ? 1 : 2);
        if (change == core::ShaderGraphChange::Removed)
            outline.setStyle(Qt::DashLine);
        painter.setPen(outline);
        painter.setBrush(themeColor(QStringLiteral("color.bg.raised")));
        painter.drawRoundedRect(box, radius, radius);
        if (m_zoom >= kTitlesShownFrom) {
            const QRectF inner = box.adjusted(inset, inset, -inset, -inset);
            painter.setFont(titleFont);
            painter.setPen(themeColor(QStringLiteral("color.text.primary")));
            const qreal titleHeight = QFontMetricsF(titleFont).height();
            painter.drawText(QRectF(inner.topLeft(), QSizeF(inner.width(), titleHeight)), Qt::AlignLeft | Qt::AlignVCenter,
                             QFontMetricsF(titleFont).elidedText(note.title, Qt::ElideRight, inner.width()));
            if (m_zoom >= kPortsShownFrom) {
                painter.setFont(textFont);
                painter.setPen(themeColor(QStringLiteral("color.text.muted")));
                painter.drawText(inner.adjusted(0, titleHeight + inset / 2, 0, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, note.content);
            }
        }
        if (change != core::ShaderGraphChange::Same)
            paintBadge(painter, box, change);
        painter.setOpacity(1.0);
    }
}

void ShaderGraphCanvas::paintStacks(QPainter &painter, const QRectF &visible)
{
    if (m_graph.subGraph)
        return;
    const qreal radius = themeRadius(QStringLiteral("md"));
    const qreal inset = themeSpace(QStringLiteral("sm"));
    const QFont titleFont = themeFont(QStringLiteral("md"));
    const QFont blockFont = themeFont(QStringLiteral("sm"));
    const auto paintStack = [&](const core::ShaderGraphStack &stack, const QRectF &box, const QString &title) {
        if (!box.intersects(visible))
            return;
        painter.setOpacity(m_changes ? kUnchangedOpacity : 1.0);
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
        painter.setBrush(themeColor(QStringLiteral("color.bg.panel")));
        painter.drawRoundedRect(box, radius, radius);
        if (m_zoom >= kTitlesShownFrom) {
            painter.setFont(titleFont);
            painter.setPen(themeColor(QStringLiteral("color.text.primary")));
            painter.drawText(QRectF(box.left() + inset, box.top(), box.width() - 2 * inset, metrics().stackHeader),
                             Qt::AlignLeft | Qt::AlignVCenter, title);
        }
        painter.setOpacity(1.0);
        for (const QString &id : stack.blocks) {
            const core::ShaderGraphNode *block = m_graph.node(id);
            if (!block || !m_layout.nodes.contains(id))
                continue;
            const QRectF blockBox = m_layout.nodes.value(id);
            const core::ShaderGraphChange change = changeOf(id);
            painter.setOpacity(m_changes && change == core::ShaderGraphChange::Same ? kUnchangedOpacity
                               : change == core::ShaderGraphChange::Removed       ? kRemovedOpacity
                                                                                  : 1.0);
            QPen outline(themeColor(change == core::ShaderGraphChange::Same ? QStringLiteral("color.line.subtle") : changeToken(change)),
                         change == core::ShaderGraphChange::Same ? 1 : 2);
            if (change == core::ShaderGraphChange::Removed)
                outline.setStyle(Qt::DashLine);
            if (id == m_chosen)
                outline = QPen(themeColor(QStringLiteral("color.text.primary")), 2);
            painter.setPen(outline);
            painter.setBrush(themeColor(QStringLiteral("color.bg.card")));
            painter.drawRoundedRect(blockBox, themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
            for (const int portId : m_layout.shownPorts.value(id)) {
                const core::ShaderGraphPort *port = block->port(portId);
                const QPointF pin = m_layout.pins.value(id).value(portId);
                const bool wired = m_wired.contains({id, portId});
                painter.setPen(QPen(themeColor(portToken(port->type)), 1.5));
                painter.setBrush(wired ? QBrush(themeColor(portToken(port->type))) : QBrush(Qt::NoBrush));
                painter.drawEllipse(pin, kPinRadius, kPinRadius);
                if (!wired && port->isColor && !port->value.isEmpty()) {
                    // An unwired colour block shows its colour, like Unity's swatch.
                    const qreal side = blockBox.height() - 2 * inset;
                    painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
                    painter.setBrush(colourOf(port->value));
                    painter.drawRoundedRect(QRectF(blockBox.right() - inset - side, blockBox.top() + inset, side, side), 2, 2);
                }
            }
            if (m_zoom >= kTitlesShownFrom) {
                painter.setFont(blockFont);
                QRectF textBox = blockBox.adjusted(2 * kPinRadius + 2 * inset, 0, -inset - blockBox.height(), 0);
                // An unwired block shows what it uses at its right end: a number, or what Unity fills in.
                const QList<int> ports = m_layout.shownPorts.value(id);
                const core::ShaderGraphPort *first = ports.isEmpty() ? nullptr : block->port(ports.first());
                const QString value = first && !m_wired.contains({id, first->id}) ? inlineValue(*first) : QString();
                if (!value.isEmpty() && m_zoom >= kPortsShownFrom) {
                    const qreal valueWidth = QFontMetricsF(blockFont).horizontalAdvance(value);
                    painter.setPen(themeColor(QStringLiteral("color.text.muted")));
                    painter.drawText(QRectF(blockBox.right() - inset - valueWidth, blockBox.top(), valueWidth, blockBox.height()),
                                     Qt::AlignRight | Qt::AlignVCenter, value);
                    textBox.setRight(blockBox.right() - 2 * inset - valueWidth);
                }
                painter.setPen(themeColor(QStringLiteral("color.text.primary")));
                painter.drawText(textBox, Qt::AlignLeft | Qt::AlignVCenter,
                                 QFontMetricsF(blockFont).elidedText(block->title, Qt::ElideRight, textBox.width()));
            }
            if (change != core::ShaderGraphChange::Same)
                paintBadge(painter, blockBox, change, true);
            painter.setOpacity(1.0);
        }
    };
    paintStack(m_graph.vertex, m_layout.vertex, core::L(QStringLiteral("shaderGraph.vertex")));
    paintStack(m_graph.fragment, m_layout.fragment, core::L(QStringLiteral("shaderGraph.fragment")));
}

void ShaderGraphCanvas::paintEdges(QPainter &painter, const QRectF &visible)
{
    painter.setBrush(Qt::NoBrush);
    const qreal width = std::max(2.0, 1.5 / m_zoom);
    for (const core::ShaderGraphEdge &edge : m_graph.edges) {
        const auto fromPins = m_layout.pins.constFind(edge.fromNode);
        const auto toPins = m_layout.pins.constFind(edge.toNode);
        if (fromPins == m_layout.pins.cend() || toPins == m_layout.pins.cend() || !fromPins->contains(edge.fromPort)
            || !toPins->contains(edge.toPort))
            continue;
        const QPointF from = fromPins->value(edge.fromPort);
        const QPointF to = toPins->value(edge.toPort);
        const QRectF span = QRectF(from, to).normalized().adjusted(-60, -10, 60, 10);
        if (!span.intersects(visible))
            continue;
        const QString key = edge.key();
        const bool added = m_changes && m_changes->edgesAdded.contains(key);
        const bool removed = m_changes && m_changes->edgesRemoved.contains(key);
        const core::ShaderGraphNode *source = m_graph.node(edge.fromNode);
        const core::ShaderGraphPort *port = source ? source->port(edge.fromPort) : nullptr;
        QString token = port ? portToken(port->type) : QStringLiteral("color.shader.other");
        if (added)
            token = changeToken(core::ShaderGraphChange::Added);
        else if (removed)
            token = changeToken(core::ShaderGraphChange::Removed);
        QPen pen(themeColor(token), added || removed ? width * 1.5 : width);
        pen.setCapStyle(Qt::RoundCap);
        if (removed)
            pen.setStyle(Qt::DashLine);
        painter.setOpacity(m_changes && !added && !removed ? kUnchangedOpacity : 1.0);
        painter.setPen(pen);
        painter.drawPath(wirePath(from, to));
    }
    painter.setOpacity(1.0);
}

void ShaderGraphCanvas::paintNodes(QPainter &painter, const QRectF &visible)
{
    const qreal radius = themeRadius(QStringLiteral("md"));
    const qreal inset = themeSpace(QStringLiteral("sm"));
    const QFont titleFont = themeFont(QStringLiteral("md"));
    const QFont portFont = themeFont(QStringLiteral("sm"));
    const QFontMetricsF portMetrics(portFont);
    const core::ShaderGraphMetrics sizes = metrics();

    // Where moved nodes were, as dashed outlines under everything else.
    if (m_changes && m_before) {
        QPen ghost(themeColor(changeToken(core::ShaderGraphChange::Moved)), 1.5, Qt::DashLine);
        painter.setPen(ghost);
        painter.setBrush(Qt::NoBrush);
        for (auto it = m_changes->nodes.cbegin(); it != m_changes->nodes.cend(); ++it) {
            if (!it->moved && it->change != core::ShaderGraphChange::Moved)
                continue;
            const core::ShaderGraphNode *node = m_graph.node(it.key());
            if (!node || !node->context.isEmpty() || !m_beforeLayout.nodes.contains(it.key()))
                continue;
            const QRectF was = m_beforeLayout.nodes.value(it.key());
            if (was.intersects(visible))
                painter.drawRoundedRect(was, radius, radius);
        }
    }

    for (const core::ShaderGraphNode &node : m_graph.nodes) {
        if (!node.context.isEmpty())
            continue;
        const QRectF box = m_layout.nodes.value(node.id);
        if (!box.adjusted(-200, 0, 0, 0).intersects(visible)) // inline values hang off the left
            continue;
        const core::ShaderGraphChange change = changeOf(node.id);
        painter.setOpacity(m_changes && change == core::ShaderGraphChange::Same ? kUnchangedOpacity
                           : change == core::ShaderGraphChange::Removed       ? kRemovedOpacity
                                                                              : 1.0);
        const bool redirect = node.type == QLatin1StringView("RedirectNodeData");
        QPen outline(themeColor(change == core::ShaderGraphChange::Same ? QStringLiteral("color.line.subtle") : changeToken(change)),
                     change == core::ShaderGraphChange::Same ? 1 : 2.5);
        if (change == core::ShaderGraphChange::Removed)
            outline.setStyle(Qt::DashLine);
        if (node.id == m_chosen)
            outline = QPen(themeColor(QStringLiteral("color.text.primary")), 2.5);

        // The card, its title band, then the ports.
        painter.setPen(Qt::NoPen);
        painter.setBrush(themeColor(QStringLiteral("color.bg.card")));
        painter.drawRoundedRect(box, radius, radius);
        if (!redirect) {
            QPainterPath band;
            band.addRoundedRect(box, radius, radius);
            QPainterPath top;
            top.addRect(QRectF(box.topLeft(), QSizeF(box.width(), sizes.header)));
            painter.setBrush(themeColor(QStringLiteral("color.bg.raised")));
            painter.drawPath(band.intersected(top));
            if (m_zoom >= kTitlesShownFrom) {
                painter.setFont(titleFont);
                painter.setPen(themeColor(QStringLiteral("color.text.primary")));
                const QRectF titleBox(box.left() + inset, box.top(), box.width() - 2 * inset, sizes.header);
                painter.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter,
                                 QFontMetricsF(titleFont).elidedText(node.title, Qt::ElideRight, titleBox.width()));
            }
        }
        painter.setPen(outline);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(box, radius, radius);

        const QHash<int, QPointF> pins = m_layout.pins.value(node.id);
        const bool named = m_zoom >= kPortsShownFrom && !redirect;
        painter.setFont(portFont);
        for (const int portId : m_layout.shownPorts.value(node.id)) {
            const core::ShaderGraphPort *port = node.port(portId);
            const QPointF pin = pins.value(portId);
            const bool wired = m_wired.contains({node.id, portId});
            const QColor ink = themeColor(portToken(port->type));
            painter.setPen(QPen(ink, 1.5));
            painter.setBrush(wired ? QBrush(ink) : QBrush(Qt::NoBrush));
            painter.drawEllipse(pin, kPinRadius, kPinRadius);
            if (!named)
                continue;
            painter.setPen(themeColor(QStringLiteral("color.text.muted")));
            const qreal half = sizes.row / 2;
            if (port->output) {
                painter.drawText(QRectF(box.left(), pin.y() - half, pin.x() - kPinRadius - inset - box.left(), sizes.row),
                                 Qt::AlignRight | Qt::AlignVCenter, port->name);
            } else {
                painter.drawText(QRectF(pin.x() + kPinRadius + inset, pin.y() - half, box.right() - pin.x(), sizes.row),
                                 Qt::AlignLeft | Qt::AlignVCenter, port->name);
                if (wired)
                    continue;
                // An unconnected input shows what it uses beside the node, as Unity does.
                const QString value = inlineValue(*port);
                const bool swatch = port->isColor && !port->value.isEmpty();
                if (value.isEmpty() && !swatch)
                    continue;
                const qreal textWidth = value.isEmpty() ? 0 : portMetrics.horizontalAdvance(value) + 2 * inset;
                const qreal swatchWidth = swatch ? sizes.row - inset : 0;
                const qreal chipWidth = textWidth + swatchWidth + (swatch && !value.isEmpty() ? inset : 0) + (swatch ? inset : 0);
                const QRectF chip(box.left() - inset - chipWidth, pin.y() - half + 2, chipWidth, sizes.row - 4);
                painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
                painter.setBrush(themeColor(QStringLiteral("color.bg.raised")));
                painter.drawRoundedRect(chip, themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
                painter.setPen(QPen(ink, 1.5));
                painter.drawLine(QPointF(chip.right(), pin.y()), QPointF(pin.x() - kPinRadius, pin.y()));
                if (swatch) {
                    const QRectF square(chip.left() + inset / 2, chip.top() + 3, swatchWidth, chip.height() - 6);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(colourOf(port->value));
                    painter.drawRoundedRect(square, 2, 2);
                }
                if (!value.isEmpty()) {
                    painter.setPen(themeColor(QStringLiteral("color.text.muted")));
                    painter.drawText(QRectF(chip.right() - textWidth, chip.top(), textWidth, chip.height()), Qt::AlignCenter, value);
                }
            }
        }
        if (change != core::ShaderGraphChange::Same && !redirect)
            paintBadge(painter, box, change);
        painter.setOpacity(1.0);
    }
}

void ShaderGraphCanvas::paintBadge(QPainter &painter, const QRectF &box, core::ShaderGraphChange change, bool beside)
{
    if (m_zoom < kTitlesShownFrom)
        return;
    const QFont font = themeFont(QStringLiteral("sm"));
    const QFontMetricsF metrics(font);
    const QString word = changeWord(change);
    const qreal pad = themeSpace(QStringLiteral("xs"));
    const QSizeF size(metrics.horizontalAdvance(word) + 2 * pad + 2, metrics.height() + pad);
    // On a node's top edge; for a block, outside the stack beside it, clear of the block's value.
    const QRectF badge = beside ? QRectF(box.right() + 2 * pad, box.center().y() - size.height() / 2, size.width(), size.height())
                                : QRectF(box.right() - size.width() - pad, box.top() - size.height() / 2, size.width(), size.height());
    const QColor ink = themeColor(changeToken(change));
    painter.setPen(QPen(ink, 1));
    painter.setBrush(themeColor(QStringLiteral("color.bg.canvas")));
    painter.drawRoundedRect(badge, themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
    painter.setFont(font);
    painter.setPen(ink);
    painter.drawText(badge, Qt::AlignCenter, word);
}

void ShaderGraphCanvas::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_fitted)
        fit(false);
}

void ShaderGraphCanvas::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    m_frame->stop();
    step();
    m_pressAt = event->position();
    m_lastDrag = event->position();
    m_pressed = true;
    m_dragging = false;
    event->accept();
}

void ShaderGraphCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_pressed) {
        setCursor(nodeAt(event->position()).isEmpty() ? Qt::OpenHandCursor : Qt::PointingHandCursor);
        return;
    }
    if (!m_dragging && QLineF(m_pressAt, event->position()).length() < kDragStart)
        return;
    m_dragging = true;
    setCursor(Qt::ClosedHandCursor);
    panBy(event->position() - m_lastDrag);
    m_lastDrag = event->position();
}

void ShaderGraphCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_pressed && !m_dragging && event->button() == Qt::LeftButton) {
        const QString id = nodeAt(event->position());
        choose(id, false);
        emit chosen(id);
    }
    m_pressed = false;
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void ShaderGraphCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    event->accept();
    fit(true);
}

void ShaderGraphCanvas::wheelEvent(QWheelEvent *event)
{
    const QPoint pixels = event->pixelDelta();
    const QPoint angle = event->angleDelta();
    const bool touchpad = event->pointingDevice()->type() == QInputDevice::DeviceType::TouchPad || !pixels.isNull()
        || event->phase() != Qt::NoScrollPhase || angle.x() != 0 || angle.y() % kNotch != 0;
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    event->accept();
    // As in All versions: a notch zooms, Ctrl or Shift + notch scrolls, two fingers pan and a
    // pinch (Ctrl + fingers on Windows) zooms.
    if (touchpad && !modifiers.testFlag(Qt::ControlModifier)) {
        panBy(pixels.isNull() ? QPointF(angle) / 4 : QPointF(pixels));
        return;
    }
    if (!touchpad && (modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier))) {
        const int delta = angle.y() != 0 ? angle.y() : angle.x();
        panBy(modifiers.testFlag(Qt::ShiftModifier) ? QPointF(delta, 0) : QPointF(0, delta));
        return;
    }
    zoomAt(std::pow(kNotchZoom, angle.y() / double(kNotch)), event->position());
}

void ShaderGraphCanvas::keyPressEvent(QKeyEvent *event)
{
    const qreal stepPixels = 60;
    switch (event->key()) {
    case Qt::Key_Left:
        panBy(QPointF(stepPixels, 0));
        break;
    case Qt::Key_Right:
        panBy(QPointF(-stepPixels, 0));
        break;
    case Qt::Key_Up:
        panBy(QPointF(0, stepPixels));
        break;
    case Qt::Key_Down:
        panBy(QPointF(0, -stepPixels));
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomAt(1.25, QPointF(width() / 2.0, height() / 2.0));
        break;
    case Qt::Key_Minus:
        zoomAt(1 / 1.25, QPointF(width() / 2.0, height() / 2.0));
        break;
    case Qt::Key_Home:
    case Qt::Key_0:
        fit(true);
        break;
    case Qt::Key_Escape:
        choose({}, false);
        emit chosen({});
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}

bool ShaderGraphCanvas::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const core::ShaderGraphNode *node = m_graph.node(nodeAt(help->pos()));
        if (!node) {
            QToolTip::hideText();
            return true;
        }
        QString tip = node->title;
        if (const QString kind = core::ShaderGraphs::wordsOf(node->type); kind != node->title && node->context.isEmpty())
            tip += QLatin1Char(0x0a) + kind;
        if (const core::ShaderGraphChange change = changeOf(node->id); change != core::ShaderGraphChange::Same)
            tip += QLatin1Char(0x0a) + changeWord(change);
        QToolTip::showText(help->globalPos(), tip, this);
        return true;
    }
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            m_fitted = false;
            m_frame->stop();
            anchorAt(gesture->position());
            m_zoom = std::clamp(m_zoom * (1 + gesture->value()), minZoom(), kMaxZoom);
            m_logZoom.jump(std::log(m_zoom));
            emit zoomChanged();
            update();
            return true;
        }
        if (gesture->gestureType() == Qt::SmartZoomNativeGesture) {
            fit(true);
            return true;
        }
    }
    return QWidget::event(event);
}

// ---------------------------------------------------------------------------------------------
// The viewer

ShaderGraphView::ShaderGraphView(QWidget *parent)
    : QWidget(parent)
    , m_mode(new SegmentedToggle(this))
    , m_summary(new QLabel(this))
    , m_message(new QLabel(this))
    , m_canvas(new ShaderGraphCanvas(this))
    , m_list(new QListWidget(this))
{
    m_mode->addOption({}, core::L(QStringLiteral("shaderGraph.before")));
    m_mode->addOption({}, core::L(QStringLiteral("shaderGraph.now")));
    m_mode->addOption({}, core::L(QStringLiteral("shaderGraph.changes")));
    m_mode->setToolTip(core::L(QStringLiteral("shaderGraph.modeHint")));
    m_mode->setAccessibleName(core::L(QStringLiteral("shaderGraph.modeHint")));
    m_mode->setCurrentIndex(2);
    connect(m_mode, &SegmentedToggle::currentIndexChanged, this, [this] { showMode(true); });

    m_summary->setForegroundRole(QPalette::PlaceholderText);
    m_summary->setWordWrap(true);
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_message->setForegroundRole(QPalette::PlaceholderText);
    m_message->hide();
    m_canvas->setToolTip(QString()); // the canvas answers tooltips itself, per node
    connect(m_canvas, &ShaderGraphCanvas::zoomChanged, this, &ShaderGraphView::zoomChanged);
    connect(m_canvas, &ShaderGraphCanvas::chosen, this, [this](const QString &id) {
        for (int row = 0; row < m_list->count(); ++row) {
            if (m_list->item(row)->data(Qt::UserRole).toString() == id && !id.isEmpty()) {
                const QSignalBlocker quiet(m_list);
                m_list->setCurrentRow(row);
                return;
            }
        }
        m_list->clearSelection();
    });

    m_list->setAccessibleName(core::L(QStringLiteral("shaderGraph.listName")));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setWordWrap(true);
    m_list->setUniformItemSizes(false);
    m_list->setMaximumHeight(themeSize(QStringLiteral("shaderGraph.listHeight"), 112));
    connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        if (item)
            m_canvas->choose(item->data(Qt::UserRole).toString(), true);
    });

    m_buttons = new QHBoxLayout;
    const int margin = themeSpace(QStringLiteral("md"));
    m_buttons->setContentsMargins(margin, themeSpace(QStringLiteral("xs")), margin, 0);
    m_buttons->setSpacing(themeSpace(QStringLiteral("xs")));
    m_buttons->addWidget(m_mode);
    m_buttons->addStretch(1);

    auto *summaryRow = new QHBoxLayout;
    summaryRow->setContentsMargins(margin, 0, margin, 0);
    summaryRow->addWidget(m_summary, 1);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addLayout(m_buttons);
    layout->addLayout(summaryRow);
    layout->addWidget(m_canvas, 1);
    layout->addWidget(m_message, 1);
    layout->addWidget(m_list);
}

void ShaderGraphView::showGraphs(const QByteArray &before, const QByteArray &after)
{
    m_hasBefore = !before.isEmpty();
    m_hasNow = !after.isEmpty();
    const int generation = ++m_generation;
    QPointer<ShaderGraphView> self(this);
    auto *watcher = new QFutureWatcher<Read>(this);
    connect(watcher, &QFutureWatcher<Read>::finished, this, [self, watcher, generation] {
        watcher->deleteLater();
        if (self)
            self->present(watcher->result(), generation);
    });
    watcher->setFuture(QtConcurrent::run([before, after] {
        Read read;
        read.before = before.isEmpty() ? core::ShaderGraph() : core::ShaderGraphs::parse(before);
        read.now = after.isEmpty() ? core::ShaderGraph() : core::ShaderGraphs::parse(after);
        if (read.before.ok && read.now.ok)
            read.changes = core::ShaderGraphs::compare(read.before, read.now);
        read.combined = core::ShaderGraphs::combined(read.before, read.now);
        return read;
    }));
}

void ShaderGraphView::setAssets(const QHash<QString, QString> &assets)
{
    m_assets = assets;
    m_canvas->setAssets(assets);
    fillChanges();
}

qreal ShaderGraphView::currentZoom() const
{
    return m_canvas->isVisible() ? m_canvas->zoom() : 0;
}

void ShaderGraphView::setZoom(qreal zoom)
{
    m_canvas->setZoom(zoom);
}

void ShaderGraphView::setZoomControls(QWidget *controls)
{
    if (m_buttons->indexOf(controls) < 0)
        m_buttons->addWidget(controls);
}

void ShaderGraphView::present(const Read &read, int generation)
{
    if (generation != m_generation)
        return;
    m_read = read;
    const bool beforeOk = !m_hasBefore || read.before.ok;
    const bool nowOk = !m_hasNow || read.now.ok;
    if (!beforeOk || !nowOk || (!read.before.ok && !read.now.ok)) {
        const bool legacy = read.before.legacy || read.now.legacy;
        m_message->setText(core::L(legacy ? QStringLiteral("shaderGraph.olderUnity") : QStringLiteral("shaderGraph.cantRead")));
        m_message->show();
        m_canvas->hide();
        m_list->hide();
        m_mode->hide();
        m_summary->hide();
        emit zoomChanged();
        return;
    }
    m_message->hide();
    m_canvas->show();
    m_summary->show();
    const bool both = read.before.ok && read.now.ok;
    m_mode->setVisible(both);
    showMode(false);
    fillChanges();
    emit zoomChanged();
}

void ShaderGraphView::showMode(bool keepView)
{
    const bool both = m_read.before.ok && m_read.now.ok;
    const int mode = both ? m_mode->currentIndex() : (m_read.now.ok ? 1 : 0);
    if (mode == 0)
        m_canvas->setGraph(m_read.before, nullptr, nullptr, keepView);
    else if (mode == 1)
        m_canvas->setGraph(m_read.now, nullptr, nullptr, keepView);
    else
        m_canvas->setGraph(m_read.combined, &m_read.changes, &m_read.before, keepView);
    m_list->setVisible(both && mode == 2 && m_list->count() > 0);
}

QString ShaderGraphView::nodeName(const core::ShaderGraphNode &node) const
{
    return node.title.isEmpty() ? core::ShaderGraphs::wordsOf(node.type) : node.title;
}

QString ShaderGraphView::valueText(const QString &value) const
{
    if (const QString file = m_assets.value(value.toLower()); !file.isEmpty())
        return QFileInfo(file).fileName();
    return value.isEmpty() ? core::L(QStringLiteral("shaderGraph.nothing")) : value;
}

QString ShaderGraphView::fieldText(const core::ShaderGraphFieldChange &field, const QString &owner) const
{
    using What = core::ShaderGraphFieldChange::What;
    // A block's one port and a property's value carry the row's own name: say only how it changed.
    if ((field.what == What::Port || field.what == What::Value) && !field.name.isEmpty() && field.name == owner)
        return core::L(QStringLiteral("shaderGraph.field.valueOnly"),
                       {{QStringLiteral("before"), valueText(field.before)}, {QStringLiteral("now"), valueText(field.now)}});
    const QVariantMap values{{QStringLiteral("name"), field.name.startsWith(QLatin1StringView("m_")) ? core::ShaderGraphs::wordsOf(field.name) : field.name},
                             {QStringLiteral("before"), valueText(field.before)},
                             {QStringLiteral("now"), valueText(field.now)}};
    switch (field.what) {
    case What::Title:
        return core::L(QStringLiteral("shaderGraph.field.title"), values);
    case What::PortAdded:
        return core::L(QStringLiteral("shaderGraph.field.portAdded"), values);
    case What::PortRemoved:
        return core::L(QStringLiteral("shaderGraph.field.portRemoved"), values);
    case What::Name:
        return core::L(QStringLiteral("shaderGraph.field.renamed"), values);
    case What::Reference:
        return core::L(QStringLiteral("shaderGraph.field.reference"), values);
    case What::Value:
        if (field.name.isEmpty())
            return core::L(QStringLiteral("shaderGraph.field.noteText"));
        return core::L(QStringLiteral("shaderGraph.field.value"), values);
    case What::Port:
    case What::Setting:
        if (field.before.isEmpty())
            return core::L(QStringLiteral("shaderGraph.field.settingAdded"), values);
        if (field.now.isEmpty())
            return core::L(QStringLiteral("shaderGraph.field.settingRemoved"), values);
        return core::L(QStringLiteral("shaderGraph.field.value"), values);
    }
    return {};
}

void ShaderGraphView::fillChanges()
{
    m_list->clear();
    const bool both = m_read.before.ok && m_read.now.ok;
    const core::ShaderGraph &shown = m_read.now.ok ? m_read.now : m_read.before;
    const QString kind = core::L(shown.subGraph ? QStringLiteral("shaderGraph.subGraph") : QStringLiteral("shaderGraph.graph"));
    if (!both) {
        m_summary->setText(core::L(m_read.now.ok ? QStringLiteral("shaderGraph.summary.new") : QStringLiteral("shaderGraph.summary.deleted"),
                                   {{QStringLiteral("kind"), kind},
                                    {QStringLiteral("nodes"), core::Ln(QStringLiteral("shaderGraph.count.nodes"), int(shown.nodes.size()))}}));
        m_list->hide();
        return;
    }
    const core::ShaderGraphChanges &changes = m_read.changes;
    if (changes.isEmpty()) {
        m_summary->setText(core::L(QStringLiteral("shaderGraph.summary.same")));
        m_list->hide();
        return;
    }
    QStringList parts;
    if (changes.nodesAdded > 0)
        parts << core::Ln(QStringLiteral("shaderGraph.count.added"), changes.nodesAdded);
    if (changes.nodesRemoved > 0)
        parts << core::Ln(QStringLiteral("shaderGraph.count.removed"), changes.nodesRemoved);
    if (changes.nodesChanged > 0)
        parts << core::Ln(QStringLiteral("shaderGraph.count.changed"), changes.nodesChanged);
    if (changes.nodesMoved > 0)
        parts << core::Ln(QStringLiteral("shaderGraph.count.moved"), changes.nodesMoved);
    if (!changes.edgesAdded.isEmpty())
        parts << core::Ln(QStringLiteral("shaderGraph.count.wiresAdded"), int(changes.edgesAdded.size()));
    if (!changes.edgesRemoved.isEmpty())
        parts << core::Ln(QStringLiteral("shaderGraph.count.wiresRemoved"), int(changes.edgesRemoved.size()));
    if (!changes.inputs.isEmpty())
        parts << core::Ln(QStringLiteral("shaderGraph.count.inputs"), int(changes.inputs.size()));
    if (!changes.notes.isEmpty())
        parts << core::Ln(QStringLiteral("shaderGraph.count.notes"), int(changes.notes.size()));
    if (!changes.targets.isEmpty())
        parts << core::L(QStringLiteral("shaderGraph.count.settings"));
    m_summary->setText(parts.join(QStringLiteral(" · ")));

    const QFont font = themeFont(QStringLiteral("sm"));
    const auto addRow = [&](const QString &icon, const QString &token, const QString &text, const QString &nodeId) {
        auto *item = new QListWidgetItem(themeIcon(icon, token), text, m_list);
        item->setData(Qt::UserRole, nodeId);
        item->setFont(font);
        item->setToolTip(text);
    };
    const auto iconOf = [](core::ShaderGraphChange change) {
        switch (change) {
        case core::ShaderGraphChange::Added:
            return QStringLiteral("file-new");
        case core::ShaderGraphChange::Removed:
            return QStringLiteral("file-deleted");
        case core::ShaderGraphChange::Moved:
            return QStringLiteral("file-renamed");
        default:
            return QStringLiteral("file-edited");
        }
    };
    const auto describe = [&](const QString &name, const core::ShaderGraphItemChange &item, const QString &owner) {
        switch (item.change) {
        case core::ShaderGraphChange::Added:
            return core::L(QStringLiteral("shaderGraph.row.added"), {{QStringLiteral("name"), name}});
        case core::ShaderGraphChange::Removed:
            return core::L(QStringLiteral("shaderGraph.row.removed"), {{QStringLiteral("name"), name}});
        case core::ShaderGraphChange::Moved:
            return core::L(QStringLiteral("shaderGraph.row.moved"), {{QStringLiteral("name"), name}});
        default:
            break;
        }
        QStringList fields;
        for (const core::ShaderGraphFieldChange &field : item.fields)
            fields << fieldText(field, owner);
        if (item.moved)
            fields << core::L(QStringLiteral("shaderGraph.row.alsoMoved"));
        return core::L(QStringLiteral("shaderGraph.row.changed"), {{QStringLiteral("name"), name}, {QStringLiteral("what"), fields.join(QStringLiteral("; "))}});
    };

    // Nodes in the order they stand on the canvas, left to right, so the list reads like the graph.
    QList<const core::ShaderGraphNode *> nodes;
    for (auto it = changes.nodes.cbegin(); it != changes.nodes.cend(); ++it) {
        if (const core::ShaderGraphNode *node = m_read.combined.node(it.key()))
            nodes.append(node);
    }
    std::sort(nodes.begin(), nodes.end(), [](const core::ShaderGraphNode *a, const core::ShaderGraphNode *b) {
        return a->rect.x() != b->rect.x() ? a->rect.x() < b->rect.x() : a->id < b->id;
    });
    for (const core::ShaderGraphNode *node : nodes) {
        const core::ShaderGraphItemChange item = changes.nodes.value(node->id);
        addRow(iconOf(item.change), ShaderGraphCanvas::changeToken(item.change), describe(nodeName(*node), item, node->title), node->id);
    }
    for (auto it = changes.inputs.cbegin(); it != changes.inputs.cend(); ++it) {
        const core::ShaderGraphInput *input = m_read.now.input(it.key());
        if (!input)
            input = m_read.before.input(it.key());
        if (!input)
            continue;
        const QString name = core::L(QStringLiteral("shaderGraph.inputName"), {{QStringLiteral("name"), input->name}});
        addRow(iconOf(it->change), ShaderGraphCanvas::changeToken(it->change), describe(name, *it, input->name), {});
    }
    for (auto it = changes.notes.cbegin(); it != changes.notes.cend(); ++it) {
        QString title;
        for (const core::ShaderGraphNote &note : m_read.combined.notes) {
            if (note.id == it.key())
                title = note.title;
        }
        const QString name = core::L(QStringLiteral("shaderGraph.noteName"), {{QStringLiteral("name"), title}});
        addRow(iconOf(it->change), ShaderGraphCanvas::changeToken(it->change), describe(name, *it, QString()), {});
    }
    for (auto it = changes.targets.cbegin(); it != changes.targets.cend(); ++it) {
        QString type;
        for (const core::ShaderGraphTarget &target : m_read.now.targets + m_read.before.targets) {
            if (target.id == it.key())
                type = core::ShaderGraphs::wordsOf(target.type);
        }
        const QString name = core::L(QStringLiteral("shaderGraph.targetName"), {{QStringLiteral("name"), type}});
        addRow(iconOf(it->change), ShaderGraphCanvas::changeToken(it->change), describe(name, *it, QString()), {});
    }
    m_list->setVisible(m_mode->currentIndex() == 2 && m_list->count() > 0);
}

} // namespace gitease::ui
