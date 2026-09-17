#include "ui/widgets/TimelineDelegate.h"

#include "core/history/TimelineLayout.h"
#include "ui/models/TimelineModel.h"

#include <QApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

namespace gitease::ui {
namespace {

constexpr int kLaneWidth = 22;
constexpr int kLeftMargin = 10;
constexpr int kDotRadius = 5;

int headerHeight(const QFontMetrics &metrics)
{
    return metrics.height() + 14;
}

int bodyHeight(const QFontMetrics &metrics)
{
    return metrics.height() * 2 + 16;
}

void drawArrowHead(QPainter &painter, const QPointF &tip, qreal direction, const QColor &color)
{
    QPainterPath head;
    head.moveTo(tip);
    head.lineTo(tip.x() - direction * 7, tip.y() - 4.5);
    head.lineTo(tip.x() - direction * 7, tip.y() + 4.5);
    head.closeSubpath();
    painter.fillPath(head, color);
}

} // namespace

QColor TimelineDelegate::laneColor(int colorIndex)
{
    // Distinct in both light and dark themes; index 0 (main / current) is blue.
    static const QColor colors[core::kTimelineColorCount] = {
        QColor(0x3d, 0x7a, 0xd6), QColor(0xe0, 0x7b, 0x39), QColor(0x2e, 0x9e, 0x5b), QColor(0x9b, 0x59, 0xd0),
        QColor(0xd1, 0x49, 0x7b), QColor(0x1f, 0xa3, 0xa3), QColor(0xc9, 0xa2, 0x27), QColor(0xd1, 0x4b, 0x4b),
    };
    return colors[qBound(0, colorIndex, core::kTimelineColorCount - 1)];
}

QString TimelineDelegate::dayHeading(const QDate &date, const QDate &today)
{
    if (date == today)
        return tr("Today");
    if (date == today.addDays(-1))
        return tr("Yesterday");
    const QLocale locale;
    return date.year() == today.year() ? locale.toString(date, QStringLiteral("dddd, d MMMM"))
                                       : locale.toString(date, QStringLiteral("d MMMM yyyy"));
}

QString TimelineDelegate::friendlyTime(const QDateTime &when, const QDateTime &now)
{
    const QLocale locale;
    const qint64 seconds = when.secsTo(now);
    if (seconds >= 0 && seconds < 60)
        return tr("just now");
    if (seconds >= 0 && seconds < 3600)
        return tr("%1 min ago").arg(seconds / 60);
    if (seconds >= 0 && when.date() == now.date())
        return tr("%1 h ago").arg(seconds / 3600);
    const QString time = locale.toString(when.time(), QLocale::ShortFormat);
    if (when.date() == now.date().addDays(-1))
        return tr("yesterday %1").arg(time);
    if (when.date().year() == now.date().year())
        return QStringLiteral("%1 %2").arg(locale.toString(when.date(), QStringLiteral("d MMM")), time);
    return locale.toString(when.date(), QStringLiteral("d MMM yyyy"));
}

void TimelineDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const TimelineModel *>(index.model());
    const core::TimelineRow *row = model ? model->rowAt(index.row()) : nullptr;
    if (!row) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }
    const core::Timeline &timeline = model->timeline();
    const QWidget *widget = option.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    const QFontMetrics metrics = option.fontMetrics;
    const QRect rect = option.rect;

    const bool header = model->startsNewDay(index.row());
    const int headerSize = header ? headerHeight(metrics) : 0;
    const QRect body(rect.left(), rect.top() + headerSize, rect.width(), rect.height() - headerSize);

    // Selection and hover highlight only behind the snapshot itself, not the day heading.
    QStyleOptionViewItem panel = option;
    initStyleOption(&panel, index);
    panel.rect = body;
    panel.text.clear();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const qreal dotY = body.center().y() + 0.5;
    const auto laneX = [&](int lane) {
        return qreal(rect.left() + kLeftMargin + timeline.lanes[lane].column * kLaneWidth + kLaneWidth / 2);
    };
    const int textLeft = rect.left() + kLeftMargin + timeline.columnCount * kLaneWidth + 8;
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const QColor textColor = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
    const QColor quietColor = option.palette.color(QPalette::PlaceholderText);
    const QColor background = option.palette.color(QPalette::Base);

    if (header) {
        QFont headingFont = option.font;
        headingFont.setBold(true);
        painter->setFont(headingFont);
        painter->setPen(quietColor);
        painter->drawText(QRect(textLeft, rect.top(), rect.right() - textLeft, headerSize - 4),
                          Qt::AlignLeft | Qt::AlignBottom,
                          dayHeading(row->snapshot.when.date(), QDate::currentDate()));
    }

    // Lane lines: each version is a straight vertical line for as long as it exists.
    for (const core::TimelineLane &lane : timeline.lanes) {
        if (index.row() < lane.topRow || index.row() > lane.bottomRow)
            continue;
        const int laneIndex = int(&lane - timeline.lanes.constData());
        const qreal top = index.row() == lane.topRow ? dotY : qreal(rect.top());
        const qreal bottom = index.row() == lane.bottomRow ? dotY : qreal(rect.bottom() + 1);
        if (top < bottom) {
            painter->setPen(QPen(laneColor(lane.colorIndex), 2));
            painter->drawLine(QPointF(laneX(laneIndex), top), QPointF(laneX(laneIndex), bottom));
        }
    }

    // Arrows: "started from" points out to the new version, "brought in" points back.
    for (int arrowIndex : model->arrowsAt(index.row())) {
        const core::TimelineArrow &arrow = timeline.arrows[arrowIndex];
        const int colorLane = arrow.kind == core::TimelineArrow::Kind::Started ? arrow.toLane : arrow.fromLane;
        const QColor color = laneColor(timeline.lanes[colorLane].colorIndex);
        const qreal fromX = laneX(arrow.fromLane);
        const qreal toX = laneX(arrow.toLane);
        const qreal direction = toX > fromX ? 1.0 : -1.0;
        const QPointF tip(toX - direction * (kDotRadius + 2), dotY);
        painter->setPen(QPen(color, 2));
        painter->drawLine(QPointF(fromX, dotY), QPointF(tip.x() - direction * 6, dotY));
        drawArrowHead(*painter, tip, direction, color);
    }

    // The snapshot's dot. Snapshots that bring in another version are drawn as rings.
    const QColor dotColor = laneColor(timeline.lanes[row->lane].colorIndex);
    const QPointF center(laneX(row->lane), dotY);
    painter->setPen(QPen(row->snapshot.isMerge() ? dotColor : background, 2));
    painter->setBrush(row->snapshot.isMerge() ? background : dotColor);
    painter->drawEllipse(center, kDotRadius + 1, kDotRadius + 1);

    // First line: version labels (where a version currently is), then the description.
    int x = textLeft;
    const int lineHeight = metrics.height();
    const int firstLineTop = body.top() + 6;
    QFont labelFont = option.font;
    labelFont.setPointSizeF(labelFont.pointSizeF() * 0.9);
    const QFontMetrics labelMetrics(labelFont);
    for (int laneIndex : model->tipLanesAt(index.row())) {
        const core::TimelineLane &lane = timeline.lanes[laneIndex];
        const QString label = lane.isCurrent ? tr("%1 (you are here)").arg(lane.name) : lane.name;
        const QRect pill(x, firstLineTop, labelMetrics.horizontalAdvance(label) + 12, lineHeight);
        if (pill.right() > rect.right() - 40)
            break;
        painter->setPen(Qt::NoPen);
        painter->setBrush(laneColor(lane.colorIndex));
        painter->drawRoundedRect(pill, lineHeight / 2.0, lineHeight / 2.0);
        painter->setPen(Qt::white);
        painter->setFont(labelFont);
        painter->drawText(pill, Qt::AlignCenter, label);
        x = pill.right() + 6;
    }

    QFont subjectFont = option.font;
    subjectFont.setBold(true);
    painter->setFont(subjectFont);
    painter->setPen(textColor);
    const QRect subjectRect(x, firstLineTop, rect.right() - 8 - x, lineHeight);
    painter->drawText(subjectRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(subjectFont).elidedText(row->snapshot.subject, Qt::ElideRight, subjectRect.width()));

    // Second line: who and when, and whether it's still only on this computer.
    painter->setFont(option.font);
    const QString who = QStringLiteral("%1 · %2").arg(row->snapshot.authorName,
                                                     friendlyTime(row->snapshot.when, QDateTime::currentDateTime()));
    const QRect secondLine(textLeft, firstLineTop + lineHeight + 2, rect.right() - 8 - textLeft, lineHeight);
    painter->setPen(selected ? textColor : quietColor);
    painter->drawText(secondLine, Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(who, Qt::ElideRight, secondLine.width()));
    if (row->notUploaded) {
        const QString mark = tr("⬆ not uploaded");
        const int whoWidth = metrics.horizontalAdvance(who) + 16;
        if (whoWidth + metrics.horizontalAdvance(mark) < secondLine.width()) {
            painter->setPen(selected ? textColor : laneColor(1));
            painter->drawText(secondLine.adjusted(whoWidth, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, mark);
        }
    }
    painter->restore();
}

QSize TimelineDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const TimelineModel *>(index.model());
    const bool header = model && model->startsNewDay(index.row());
    return {option.rect.width(), bodyHeight(option.fontMetrics) + (header ? headerHeight(option.fontMetrics) : 0)};
}

} // namespace gitease::ui
