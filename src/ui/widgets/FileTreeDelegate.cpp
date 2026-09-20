#include "ui/widgets/FileTreeDelegate.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include "core/model/FileTreeModel.h"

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
    return core::ChangeKind(index.data(core::FileTreeModel::KindRole).toInt());
}

bool isFolder(const QModelIndex &index)
{
    return index.data(core::FileTreeModel::IsFolderRole).toBool();
}

QColor badgeColor(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return themeColor(QStringLiteral("color.state.added"));
    case core::ChangeKind::Modified:
        return themeColor(QStringLiteral("color.state.modified"));
    case core::ChangeKind::Deleted:
        return themeColor(QStringLiteral("color.state.deleted"));
    case core::ChangeKind::Renamed:
        return themeColor(QStringLiteral("color.state.renamed"));
    case core::ChangeKind::Conflicted:
        return themeColor(QStringLiteral("color.state.conflict"));
    }
    return themeColor(QStringLiteral("color.state.other"));
}

int badgeWidth(const QFontMetrics &metrics)
{
    int widest = 0;
    for (auto kind : {core::ChangeKind::New, core::ChangeKind::Modified, core::ChangeKind::Deleted,
                      core::ChangeKind::Renamed, core::ChangeKind::Conflicted})
        widest = std::max(widest, metrics.horizontalAdvance(FileTreeDelegate::badgeText(kind)));
    return widest + 2 * kPadding;
}

} // namespace

QString FileTreeDelegate::badgeText(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return core::L(QStringLiteral("fileTree.new"));
    case core::ChangeKind::Modified:
        return core::L(QStringLiteral("fileTree.edited"));
    case core::ChangeKind::Deleted:
        return core::L(QStringLiteral("fileTree.deleted"));
    case core::ChangeKind::Renamed:
        return core::L(QStringLiteral("fileTree.renamed"));
    case core::ChangeKind::Conflicted:
        return core::L(QStringLiteral("fileTree.bothChanged"));
    }
    return {};
}

QString FileTreeDelegate::longDescription(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return core::L(QStringLiteral("fileTree.newFile"));
    case core::ChangeKind::Modified:
        return core::L(QStringLiteral("fileTree.fileEdited"));
    case core::ChangeKind::Deleted:
        return core::L(QStringLiteral("fileTree.fileDeleted"));
    case core::ChangeKind::Renamed:
        return core::L(QStringLiteral("fileTree.fileRenamedMoved"));
    case core::ChangeKind::Conflicted:
        return core::L(QStringLiteral("fileTree.twoPeopleChangedSameFile"));
    }
    return {};
}

void FileTreeDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QWidget *widget = opt.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();

    // Background, selection highlight and the checkbox come from the platform style.
    opt.text.clear();
    opt.icon = QIcon();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

    const QRect checkRect = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, widget);
    const int left = (checkRect.isValid() && opt.features.testFlag(QStyleOptionViewItem::HasCheckIndicator)
                          ? checkRect.right()
                          : opt.rect.left())
                     + kPadding;
    QRect content(left, opt.rect.top() + 3, opt.rect.right() - kPadding - left, opt.rect.height() - 6);
    const QPalette::ColorRole textRole =
        opt.state.testFlag(QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text;
    QString text = index.data(Qt::DisplayRole).toString();

    painter->save();
    if (isFolder(index)) {
        const int iconSize = content.height() - 2;
        const QIcon folderIcon = style->standardIcon(QStyle::SP_DirIcon, nullptr, widget);
        folderIcon.paint(painter, QRect(content.left(), content.top() + 1, iconSize, iconSize));
        content.setLeft(content.left() + iconSize + kPadding);
        const QString count = QStringLiteral("  %1").arg(index.data(core::FileTreeModel::FileCountRole).toInt());
        const int countWidth = opt.fontMetrics.horizontalAdvance(count);
        painter->setPen(opt.palette.color(textRole));
        painter->drawText(content.adjusted(0, 0, -countWidth, 0), Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(text, Qt::ElideMiddle, content.width() - countWidth));
        painter->setPen(opt.palette.color(QPalette::PlaceholderText));
        painter->drawText(content, Qt::AlignVCenter | Qt::AlignRight, count);
    } else {
        const core::ChangeKind kind = kindOf(index);
        const QRect badge(content.left(), content.top(), badgeWidth(opt.fontMetrics), content.height());
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(badgeColor(kind));
        painter->drawRoundedRect(badge, 4, 4);
        painter->setPen(Qt::white);
        painter->drawText(badge, Qt::AlignCenter, badgeText(kind));

        QRect textRect = content.adjusted(badge.width() + kPadding, 0, 0, 0);

        // Somebody reserved this file: say who, right after the name.
        const QString owner = index.data(core::FileTreeModel::LockOwnerRole).toString();
        if (!owner.isEmpty()) {
            const bool mine = index.data(core::FileTreeModel::LockIsMineRole).toBool();
            const QString mark = mine ? core::L(QStringLiteral("fileTree.reservedBy"))
                                      : core::L(QStringLiteral("fileTree.reservedByPerson"), {{QStringLiteral("person"), owner}});
            const int markWidth = std::min(opt.fontMetrics.horizontalAdvance(mark) + kPadding,
                                           textRect.width() / 2);
            painter->setPen(opt.palette.color(opt.state.testFlag(QStyle::State_Selected)
                                                  ? QPalette::HighlightedText
                                                  : QPalette::PlaceholderText));
            painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignRight,
                              opt.fontMetrics.elidedText(mark, Qt::ElideRight, markWidth));
            textRect.setRight(textRect.right() - markWidth);
        }

        painter->setPen(opt.palette.color(textRole));
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(text, Qt::ElideMiddle, textRect.width()));
    }
    painter->restore();
}

QSize FileTreeDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(std::max(size.height(), option.fontMetrics.height() + 12));
    return size;
}

bool FileTreeDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                                 const QModelIndex &index)
{
    if (event->type() != QEvent::ToolTip || !index.isValid() || isFolder(index))
        return QStyledItemDelegate::helpEvent(event, view, option, index);

    QString tip = index.data(Qt::ToolTipRole).toString() + QLatin1Char('\n') + longDescription(kindOf(index));
    const QString lockOwner = index.data(core::FileTreeModel::LockOwnerRole).toString();
    if (!lockOwner.isEmpty()) {
        tip += QLatin1Char('\n');
        tip += index.data(core::FileTreeModel::LockIsMineRole).toBool()
            ? core::L(QStringLiteral("fileTree.reservedFileNobodyElseChangeUntil"))
            : core::L(QStringLiteral("fileTree.personReservedFileChangesCantSaved"), {{QStringLiteral("person"), lockOwner}});
    }
    QToolTip::showText(event->globalPos(), tip, view);
    return true;
}

} // namespace gitease::ui
