#include "ui/widgets/ChangedFilesDelegate.h"

#include "core/model/ChangedFilesModel.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kPadding = 6;

core::ChangeKind kindOf(const QModelIndex &index)
{
    return core::ChangeKind(index.data(core::ChangedFilesModel::KindRole).toInt());
}

QColor badgeColor(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return QColor(0x2e, 0x9e, 0x5b);
    case core::ChangeKind::Modified:
        return QColor(0xd0, 0x8a, 0x10);
    case core::ChangeKind::Deleted:
        return QColor(0xd1, 0x4b, 0x4b);
    case core::ChangeKind::Renamed:
        return QColor(0x3d, 0x7a, 0xd6);
    case core::ChangeKind::Conflicted:
        return QColor(0x9b, 0x59, 0xd0);
    }
    return QColor(Qt::gray);
}

int badgeWidth(const QFontMetrics &metrics)
{
    int widest = 0;
    for (auto kind : {core::ChangeKind::New, core::ChangeKind::Modified, core::ChangeKind::Deleted,
                      core::ChangeKind::Renamed, core::ChangeKind::Conflicted})
        widest = std::max(widest, metrics.horizontalAdvance(ChangedFilesDelegate::badgeText(kind)));
    return widest + 2 * kPadding;
}

} // namespace

QString ChangedFilesDelegate::badgeText(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return tr("New");
    case core::ChangeKind::Modified:
        return tr("Edited");
    case core::ChangeKind::Deleted:
        return tr("Deleted");
    case core::ChangeKind::Renamed:
        return tr("Renamed");
    case core::ChangeKind::Conflicted:
        return tr("Both changed");
    }
    return {};
}

QString ChangedFilesDelegate::longDescription(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return tr("A new file that isn't in any snapshot yet.");
    case core::ChangeKind::Modified:
        return tr("This file was edited since the last snapshot.");
    case core::ChangeKind::Deleted:
        return tr("This file was deleted since the last snapshot.");
    case core::ChangeKind::Renamed:
        return tr("This file was renamed or moved.");
    case core::ChangeKind::Conflicted:
        return tr("Two people changed the same file.");
    }
    return {};
}

void ChangedFilesDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QWidget *widget = opt.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();

    // Background, selection highlight and the checkbox come from the platform style.
    opt.text.clear();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

    const QRect checkRect = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, widget);
    const int left = (checkRect.isValid() ? checkRect.right() : opt.rect.left()) + kPadding;
    const QRect content(left, opt.rect.top() + 3, opt.rect.right() - kPadding - left, opt.rect.height() - 6);
    const core::ChangeKind kind = kindOf(index);

    const QRect badge(content.left(), content.top(), badgeWidth(opt.fontMetrics), content.height());
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(badgeColor(kind));
    painter->drawRoundedRect(badge, 4, 4);
    painter->setPen(Qt::white);
    painter->drawText(badge, Qt::AlignCenter, badgeText(kind));
    painter->restore();

    const QRect textRect = content.adjusted(badge.width() + kPadding, 0, 0, 0);
    const QString path = index.data(Qt::DisplayRole).toString();
    const QPalette::ColorRole textRole =
        opt.state.testFlag(QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text;
    painter->save();
    painter->setPen(opt.palette.color(textRole));
    // Elide in the middle so both the folder start and the file name stay visible.
    painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                      opt.fontMetrics.elidedText(path, Qt::ElideMiddle, textRect.width()));
    painter->restore();
}

QSize ChangedFilesDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(std::max(size.height(), option.fontMetrics.height() + 12));
    return size;
}

bool ChangedFilesDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                                     const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event->type() != QEvent::ToolTip || !index.isValid())
        return QStyledItemDelegate::helpEvent(event, view, option, index);

    const QString tip = index.data(Qt::ToolTipRole).toString() + QLatin1Char('\n')
                        + longDescription(kindOf(index));
    QToolTip::showText(event->globalPos(), tip, view);
    return true;
}

} // namespace gitease::ui
