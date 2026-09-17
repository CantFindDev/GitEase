#pragma once

#include "core/model/FileChange.h"

#include <QStyledItemDelegate>

namespace gitease::ui {

// Rows of a FileTreeModel: folders with an icon and file count, files with a colored
// plain-language badge ("New", "Edited", ...). Checkboxes come from the platform style.
class FileTreeDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static QString badgeText(core::ChangeKind kind);
    static QString longDescription(core::ChangeKind kind);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;
};

} // namespace gitease::ui
