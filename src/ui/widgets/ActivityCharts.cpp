#include "ui/widgets/ActivityCharts.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace gitease::ui {
namespace {

/// The room between two bars and between two people in one bar, so each reads as its own mark.
constexpr qreal kMarkGap = 2;
/// The widest a bar gets however few there are, and how round its top is.
constexpr qreal kWidestBar = 28;
constexpr qreal kBarRound = 4;
/// How much of a series is left when another one is picked out.
constexpr qreal kFaint = 0.25;
/// The ring's hole, as a share of its radius.
constexpr qreal kHole = 0.62;

/// One line of a chart's tooltip: a person and their snapshots.
QString tipLine(const QString &name, int count)
{
    return core::L(QStringLiteral("activity.tipLine"),
                   {{QStringLiteral("name"), name}, {QStringLiteral("snapshots"), core::Ln(QStringLiteral("activity.snapshots"), count)}});
}

} // namespace

QString activityShare(int count, int total)
{
    if (total <= 0 || count <= 0)
        return core::L(QStringLiteral("activity.share"), {{QStringLiteral("percent"), 0}});
    const int percent = int(std::lround(100.0 * count / total));
    return percent < 1 ? core::L(QStringLiteral("activity.shareSliver"))
                       : core::L(QStringLiteral("activity.share"), {{QStringLiteral("percent"), percent}});
}

// ---- Bars ----

ActivityBars::ActivityBars(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(core::L(QStringLiteral("activity.overTime")));
}

void ActivityBars::setData(const QList<ActivitySeries> &series, const QList<QDate> &barStarts, int barDays)
{
    m_series = series;
    m_barStarts = barStarts;
    m_barDays = std::max(1, barDays);
    m_hovered = -1;
    update();
}

void ActivityBars::setHighlighted(const QString &key)
{
    if (m_highlighted == key)
        return;
    m_highlighted = key;
    update();
}

QSize ActivityBars::sizeHint() const
{
    return {420, 200};
}

QSize ActivityBars::minimumSizeHint() const
{
    return {200, 140};
}

int ActivityBars::barTotal(int bar) const
{
    int total = 0;
    for (const ActivitySeries &series : m_series)
        total += series.perBar.value(bar);
    return total;
}

int ActivityBars::scaleTop() const
{
    int fullest = 0;
    for (int bar = 0; bar < m_barStarts.size(); ++bar)
        fullest = std::max(fullest, barTotal(bar));
    if (fullest <= 4)
        return 4;
    // The next of 1, 2, 5 times a power of ten that is even, so the middle line is a whole number.
    const double power = std::pow(10.0, std::floor(std::log10(double(fullest))));
    for (const double step : {1.0, 2.0, 4.0, 5.0, 10.0}) {
        const int top = int(step * power);
        if (top >= fullest && top % 2 == 0)
            return top;
    }
    return int(10 * power);
}

QRectF ActivityBars::plotRect() const
{
    const QFontMetrics metrics(themeFont(QStringLiteral("sm")));
    const int gutter = fittingWidth(themeFont(QStringLiteral("sm")), QLocale().toString(scaleTop())) + themeSpace(QStringLiteral("sm"));
    return QRectF(rect()).adjusted(gutter, metrics.height() / 2.0, 0, -(metrics.height() + themeSpace(QStringLiteral("xs"))));
}

int ActivityBars::barAt(qreal x) const
{
    const QRectF plot = plotRect();
    if (m_barStarts.isEmpty() || x < plot.left() || x >= plot.right() || plot.width() <= 0)
        return -1;
    return std::clamp(int((x - plot.left()) / (plot.width() / m_barStarts.size())), 0, int(m_barStarts.size()) - 1);
}

QString ActivityBars::barLabel(int bar) const
{
    const QLocale locale;
    const QDate from = m_barStarts.value(bar);
    const QString format = QStringLiteral("d MMM");
    if (m_barDays == 1)
        return locale.toString(from, format);
    return core::L(QStringLiteral("activity.barRange"), {{QStringLiteral("from"), locale.toString(from, format)},
                                                         {QStringLiteral("to"), locale.toString(from.addDays(m_barDays - 1), format)}});
}

void ActivityBars::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme &theme = Theme::instance();
    const QFont small = themeFont(QStringLiteral("sm"));
    const QFontMetrics metrics(small);
    const QLocale locale;
    const QRectF plot = plotRect();
    const int bars = int(m_barStarts.size());
    if (bars == 0 || plot.width() <= 0 || plot.height() <= 0)
        return;
    const int top = scaleTop();

    // The scale: three quiet lines, each with its number.
    painter.setFont(small);
    for (const int value : {0, top / 2, top}) {
        const qreal y = std::round(plot.bottom() - plot.height() * value / top) + 0.5;
        painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(theme.color(QStringLiteral("color.text.muted")));
        painter.drawText(QRectF(0, y - metrics.height() / 2.0, plot.left() - themeSpace(QStringLiteral("xs")), metrics.height()),
                         Qt::AlignRight | Qt::AlignVCenter, locale.toString(value));
    }

    const qreal slot = plot.width() / bars;
    const qreal barWidth = std::clamp(slot - kMarkGap, 1.0, kWidestBar);
    if (m_hovered >= 0) {
        QColor wash = theme.color(QStringLiteral("color.text.primary"));
        wash.setAlphaF(0.06f);
        painter.fillRect(QRectF(plot.left() + m_hovered * slot, plot.top(), slot, plot.height()), wash);
    }
    painter.setPen(Qt::NoPen);
    for (int bar = 0; bar < bars; ++bar) {
        const int total = barTotal(bar);
        if (total == 0)
            continue;
        const qreal left = plot.left() + bar * slot + (slot - barWidth) / 2;
        const qreal height = std::max(2.0, plot.height() * total / top);
        const QRectF whole(left, plot.bottom() - height, barWidth, height);
        // The bar's own shape, round at the top only, cuts whichever person ends up there.
        const qreal round = std::min({kBarRound, barWidth / 2, height});
        QPainterPath shape;
        shape.addRoundedRect(whole.adjusted(0, 0, 0, round), round, round);
        painter.save();
        painter.setClipRect(whole);
        painter.setClipPath(shape, Qt::IntersectClip);
        qreal bottom = whole.bottom();
        for (const ActivitySeries &series : m_series) {
            const int count = series.perBar.value(bar);
            if (count == 0)
                continue;
            const qreal part = height * count / total;
            const bool faint = !m_highlighted.isEmpty() && series.key != m_highlighted;
            painter.setOpacity(faint ? kFaint : 1.0);
            // The gap sits above each person's part; a sliver keeps its whole height instead.
            const qreal gap = part > 2 * kMarkGap && bottom - part > whole.top() + 0.5 ? kMarkGap : 0;
            painter.fillRect(QRectF(left, bottom - part + gap, barWidth, part - gap), series.color);
            bottom -= part;
        }
        painter.restore();
    }

    // The days under the first, middle and last bar; the rest are a hover away.
    painter.setPen(theme.color(QStringLiteral("color.text.muted")));
    const qreal labelTop = plot.bottom() + themeSpace(QStringLiteral("xs"));
    const auto dayText = [&](int bar) { return locale.toString(m_barStarts.at(bar), QStringLiteral("d MMM")); };
    painter.drawText(QRectF(plot.left(), labelTop, plot.width(), metrics.height()), Qt::AlignLeft | Qt::AlignVCenter, dayText(0));
    if (bars > 1) {
        // The last bar ends today whatever day it began on.
        painter.drawText(QRectF(plot.left(), labelTop, plot.width(), metrics.height()), Qt::AlignRight | Qt::AlignVCenter,
                         locale.toString(m_barStarts.last().addDays(m_barDays - 1), QStringLiteral("d MMM")));
    }
    const int needed = fittingWidth(small, dayText(0)) * 4;
    if (bars > 4 && plot.width() > needed) {
        painter.drawText(QRectF(plot.left(), labelTop, plot.width(), metrics.height()), Qt::AlignHCenter | Qt::AlignVCenter,
                         dayText(bars / 2));
    }
}

void ActivityBars::mouseMoveEvent(QMouseEvent *event)
{
    const int bar = plotRect().adjusted(0, 0, 0, height()).contains(event->position()) ? barAt(event->position().x()) : -1;
    if (bar != m_hovered) {
        m_hovered = bar;
        update();
    }
    if (bar < 0) {
        QToolTip::hideText();
        return;
    }
    QStringList lines{barLabel(bar)};
    const int total = barTotal(bar);
    if (total == 0) {
        lines.append(core::L(QStringLiteral("activity.nothingSaved")));
    } else {
        for (auto series = m_series.crbegin(); series != m_series.crend(); ++series) {
            if (series->perBar.value(bar) > 0)
                lines.append(tipLine(series->name, series->perBar.value(bar)));
        }
    }
    QToolTip::showText(event->globalPosition().toPoint(), lines.join(QLatin1Char('\n')), this);
}

void ActivityBars::leaveEvent(QEvent *)
{
    if (m_hovered >= 0) {
        m_hovered = -1;
        update();
    }
}

// ---- Ring ----

ActivityDonut::ActivityDonut(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    setAccessibleName(core::L(QStringLiteral("activity.whoSaved")));
}

void ActivityDonut::setData(const QList<ActivitySeries> &series)
{
    m_series = series;
    m_total = 0;
    for (const ActivitySeries &one : series)
        m_total += one.count;
    m_hovered = -1;
    update();
}

void ActivityDonut::setHighlighted(const QString &key)
{
    if (m_highlighted == key)
        return;
    m_highlighted = key;
    update();
}

QSize ActivityDonut::sizeHint() const
{
    return {180, 180};
}

QSize ActivityDonut::minimumSizeHint() const
{
    return {120, 120};
}

QRectF ActivityDonut::ringRect() const
{
    const qreal side = std::min(width(), height()) - 2.0;
    return QRectF((width() - side) / 2.0, (height() - side) / 2.0, side, side);
}

int ActivityDonut::partAt(const QPointF &point) const
{
    const QRectF ring = ringRect();
    const QPointF from = point - ring.center();
    const qreal distance = std::hypot(from.x(), from.y());
    if (m_total <= 0 || distance > ring.width() / 2 || distance < ring.width() / 2 * kHole)
        return -1;
    // Clockwise from the top, as the parts are drawn.
    qreal turn = std::atan2(from.x(), -from.y()) / (2 * std::numbers::pi);
    if (turn < 0)
        turn += 1;
    qreal passed = 0;
    for (int i = 0; i < m_series.size(); ++i) {
        passed += qreal(m_series.at(i).count) / m_total;
        if (turn <= passed)
            return i;
    }
    return int(m_series.size()) - 1;
}

void ActivityDonut::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme &theme = Theme::instance();
    const QRectF ring = ringRect();
    if (ring.width() <= 0 || m_total <= 0)
        return;
    const QRectF hole = QRectF(0, 0, ring.width() * kHole, ring.height() * kHole).translated(
        ring.center() - QPointF(ring.width() * kHole / 2, ring.height() * kHole / 2));
    // The surface colour between two parts keeps neighbours apart whatever their colours.
    const QColor surface = theme.color(QStringLiteral("color.bg.card"));
    qreal passed = 0;
    for (int i = 0; i < m_series.size(); ++i) {
        const ActivitySeries &series = m_series.at(i);
        if (series.count == 0)
            continue;
        const qreal share = qreal(series.count) / m_total;
        const qreal start = 90 - passed * 360;
        const qreal sweep = -share * 360;
        QPainterPath part;
        part.arcMoveTo(ring, start);
        part.arcTo(ring, start, sweep);
        part.arcTo(hole, start + sweep, -sweep);
        part.closeSubpath();
        const bool faint = !m_highlighted.isEmpty() && series.key != m_highlighted;
        painter.setOpacity(faint ? kFaint : 1.0);
        painter.fillPath(part, series.color);
        painter.setOpacity(1.0);
        if (m_series.size() > 1)
            painter.strokePath(part, QPen(surface, kMarkGap));
        if (i == m_hovered)
            painter.strokePath(part, QPen(theme.color(QStringLiteral("color.text.primary")), 1.5));
        passed += share;
    }

    QFont number = themeFont(QStringLiteral("hero"));
    number.setBold(true);
    const QFont small = themeFont(QStringLiteral("sm"));
    const QFontMetrics numberMetrics(number);
    const QFontMetrics smallMetrics(small);
    const qreal block = numberMetrics.height() + smallMetrics.height();
    const QRectF numberRect(hole.left(), hole.center().y() - block / 2, hole.width(), numberMetrics.height());
    painter.setFont(number);
    painter.setPen(theme.color(QStringLiteral("color.text.primary")));
    painter.drawText(numberRect, Qt::AlignCenter, QLocale().toString(m_total));
    painter.setFont(small);
    painter.setPen(theme.color(QStringLiteral("color.text.muted")));
    painter.drawText(QRectF(hole.left(), numberRect.bottom(), hole.width(), smallMetrics.height()), Qt::AlignCenter,
                     core::Ln(QStringLiteral("activity.snapshotsWord"), m_total));
}

void ActivityDonut::mouseMoveEvent(QMouseEvent *event)
{
    const int part = partAt(event->position());
    if (part != m_hovered) {
        m_hovered = part;
        update();
    }
    if (part < 0) {
        QToolTip::hideText();
        return;
    }
    const ActivitySeries &series = m_series.at(part);
    QToolTip::showText(event->globalPosition().toPoint(),
                       tipLine(series.name, series.count) + QLatin1Char('\n') + activityShare(series.count, m_total), this);
}

void ActivityDonut::leaveEvent(QEvent *)
{
    if (m_hovered >= 0) {
        m_hovered = -1;
        update();
    }
}

// ---- Key ----

ActivityLegend::ActivityLegend(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

void ActivityLegend::setData(const QList<ActivitySeries> &series)
{
    m_series = series;
    m_total = 0;
    for (const ActivitySeries &one : series)
        m_total += one.count;
    updateGeometry();
    update();
}

int ActivityLegend::lineHeight() const
{
    return QFontMetrics(themeFont(QStringLiteral("sm"))).height() + themeSpace(QStringLiteral("xs"));
}

QSize ActivityLegend::sizeHint() const
{
    return {160, int(m_series.size()) * lineHeight()};
}

QSize ActivityLegend::minimumSizeHint() const
{
    return {96, int(m_series.size()) * lineHeight()};
}

void ActivityLegend::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme &theme = Theme::instance();
    const QFont small = themeFont(QStringLiteral("sm"));
    const QFontMetrics metrics(small);
    painter.setFont(small);
    const int line = lineHeight();
    const qreal swatch = themeSpace(QStringLiteral("sm")) + 2;
    const int gap = themeSpace(QStringLiteral("sm"));
    // Centred in the height there is, beside the ring.
    int top = std::max(0, (height() - int(m_series.size()) * line) / 2);
    for (const ActivitySeries &series : m_series) {
        const QRectF row(0, top, width(), line);
        painter.setPen(Qt::NoPen);
        painter.setBrush(series.color);
        painter.drawRoundedRect(QRectF(0, row.center().y() - swatch / 2, swatch, swatch), 2, 2);
        const QString share = activityShare(series.count, m_total);
        const int shareWidth = fittingWidth(small, share);
        painter.setPen(theme.color(QStringLiteral("color.text.muted")));
        painter.drawText(row, Qt::AlignRight | Qt::AlignVCenter, share);
        painter.setPen(theme.color(QStringLiteral("color.text.primary")));
        const QRectF nameRect = row.adjusted(swatch + gap, 0, -(shareWidth + gap), 0);
        painter.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                         metrics.elidedText(series.name, Qt::ElideRight, int(nameRect.width())));
        top += line;
    }
}

} // namespace gitease::ui
