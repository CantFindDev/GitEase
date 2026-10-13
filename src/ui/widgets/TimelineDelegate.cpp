#include "ui/widgets/TimelineDelegate.h"
#include "ui/TagLook.h"
#include "core/model/SnapshotTags.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include "core/history/TimelineLayout.h"
#include "ui/KeptWorkText.h"
#include "ui/models/TimelineModel.h"

#include <QApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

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
    // The colours themselves are in the theme (color.version), which explains why they are chosen
    // the way they are. Asked for each time rather than cached, so a hot reload takes effect.
    return Theme::instance().versionColor(qBound(0, colorIndex, core::kTimelineColorCount - 1));
}

QString TimelineDelegate::dayHeading(const QDate &date, const QDate &today)
{
    if (date == today)
        return core::L(QStringLiteral("historyRow.today"));
    if (date == today.addDays(-1))
        return core::L(QStringLiteral("historyRow.yesterday"));
    const QLocale locale;
    return date.year() == today.year() ? locale.toString(date, QStringLiteral("dddd, d MMMM"))
                                       : locale.toString(date, QStringLiteral("d MMMM yyyy"));
}

QString TimelineDelegate::friendlyTime(const QDateTime &when, const QDateTime &now)
{
    const QLocale locale;
    const qint64 seconds = when.secsTo(now);
    if (seconds >= 0 && seconds < 60)
        return core::L(QStringLiteral("historyRow.justNow"));
    if (seconds >= 0 && seconds < 3600)
        return core::L(QStringLiteral("historyRow.countMinAgo"), {{QStringLiteral("count"), seconds / 60}});
    if (seconds >= 0 && when.date() == now.date())
        return core::L(QStringLiteral("historyRow.countHAgo"), {{QStringLiteral("count"), seconds / 3600}});
    const QString time = locale.toString(when.time(), QLocale::ShortFormat);
    if (when.date() == now.date().addDays(-1))
        return core::L(QStringLiteral("historyRow.yesterdayWhen"), {{QStringLiteral("when"), time}});
    if (when.date().year() == now.date().year())
        return QStringLiteral("%1 %2").arg(locale.toString(when.date(), QStringLiteral("d MMM")), time);
    return locale.toString(when.date(), QStringLiteral("d MMM yyyy"));
}

QString TimelineDelegate::fullTime(const QDateTime &when, const QDateTime &now)
{
    const QString exact = QLocale().toString(when, QLocale::ShortFormat);
    if (when <= now && when.date() >= now.date().addDays(-1))
        return exact + QStringLiteral(" · ") + friendlyTime(when, now);
    return when.date().year() == now.date().year() ? friendlyTime(when, now) : exact;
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

    // The dot: lane-colored for snapshots; red with a hole for kept work (put aside or backed up).
    const QColor keptColor(0xd1, 0x4b, 0x4b);
    const QColor dotColor = row->isKept ? keptColor : laneColor(timeline.lanes[row->lane].colorIndex);
    const QPointF center(laneX(row->lane), dotY);
    painter->setPen(QPen(background, 2));
    painter->setBrush(dotColor);
    painter->drawEllipse(center, kDotRadius + 1, kDotRadius + 1);
    if (row->isKept) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(background);
        painter->drawEllipse(center, 2.0, 2.0);
    }

    // First line: version labels (where a version currently is), then the description.
    int x = textLeft;
    const int lineHeight = metrics.height();
    const int firstLineTop = body.top() + 6;
    const QFont labelFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics labelMetrics(labelFont);
    struct Pill {
        QString text;
        QColor color;
    };
    QList<Pill> pills;
    const bool visiting = std::none_of(timeline.lanes.cbegin(), timeline.lanes.cend(), [](const core::TimelineLane &l) { return l.isCurrent; });
    if (visiting && timeline.headRow == index.row())
        pills.append({core::L(QStringLiteral("historyRow.here")), option.palette.color(QPalette::Highlight)});
    if (!row->isKept) {
        const core::TaggedTitle tagged = core::SnapshotTags::parse(row->snapshot.subject);
        if (const core::SnapshotTag *tag = core::SnapshotTags::find(tagged.tag))
            pills.append({TagLook::name(*tag), TagLook::color(*tag)});
        for (int laneIndex : model->tipLanesAt(index.row())) {
            const core::TimelineLane &lane = timeline.lanes[laneIndex];
            pills.append({lane.isCurrent ? core::L(QStringLiteral("historyRow.nameHere"), {{QStringLiteral("name"), lane.name}}) : core::L(QStringLiteral("historyRow.nameLatest"), {{QStringLiteral("name"), lane.name}}),
                          laneColor(lane.colorIndex)});
        }
    }
    for (const Pill &pillInfo : std::as_const(pills)) {
        const QString &label = pillInfo.text;
        const QRect pill(x, firstLineTop, labelMetrics.horizontalAdvance(label) + 12, lineHeight);
        if (pill.right() > rect.right() - 40)
            break;
        // A translucent fill in the lane's colour, bordered by it, with the name in primary text:
        // readable on every lane colour in both themes, where white on a light lane was not.
        QColor fill = pillInfo.color;
        fill.setAlphaF(float(Theme::instance().alpha(QStringLiteral("alpha.panelBorder"), 0.35)));
        painter->setPen(QPen(pillInfo.color, 1));
        painter->setBrush(fill);
        painter->drawRoundedRect(QRectF(pill).adjusted(0.5, 0.5, -0.5, -0.5), themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
        painter->setPen(option.palette.color(QPalette::Text));
        painter->setFont(labelFont);
        painter->drawText(pill, Qt::AlignCenter, label);
        x = pill.right() + 6;
    }

    QFont subjectFont = option.font;
    subjectFont.setBold(true);
    painter->setFont(subjectFont);
    painter->setPen(row->isKept && !selected ? keptColor : textColor);
    const QRect subjectRect(x, firstLineTop, rect.right() - 8 - x, lineHeight);
    const QString subject = row->isKept ? KeptWorkText::title(row->kept) : model->titleOf(row->snapshot);
    painter->drawText(subjectRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(subjectFont).elidedText(subject, Qt::ElideRight, subjectRect.width()));

    // Second line: who and when, and whether it's still only on this computer.
    painter->setFont(option.font);
    const QString who = QStringLiteral("%1 · %2").arg(row->isKept ? KeptWorkText::reason(row->kept) : row->snapshot.authorName,
                                                     friendlyTime(row->snapshot.when, QDateTime::currentDateTime()));
    const QRect secondLine(textLeft, firstLineTop + lineHeight + 2, rect.right() - 8 - textLeft, lineHeight);
    painter->setPen(selected ? textColor : quietColor);
    painter->drawText(secondLine, Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(who, Qt::ElideRight, secondLine.width()));
    int markLeft = metrics.horizontalAdvance(who) + 16;
    const auto addMark = [&](const QString &mark, const QColor &color) {
        if (markLeft + metrics.horizontalAdvance(mark) >= secondLine.width())
            return;
        painter->setPen(selected ? textColor : color);
        painter->drawText(secondLine.adjusted(markLeft, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, mark);
        markLeft += metrics.horizontalAdvance(mark) + 16;
    };
    if (!row->cameFrom.isEmpty())
        addMark(core::L(QStringLiteral("historyRow.version"), {{QStringLiteral("version"), row->cameFrom}}), laneColor(row->cameFromColor));
    if (row->notUploaded)
        addMark(core::L(QStringLiteral("historyRow.notUploaded")), laneColor(1));
    painter->restore();
}

QSize TimelineDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const TimelineModel *>(index.model());
    const bool header = model && model->startsNewDay(index.row());
    return {option.rect.width(), bodyHeight(option.fontMetrics) + (header ? headerHeight(option.fontMetrics) : 0)};
}

} // namespace gitease::ui
