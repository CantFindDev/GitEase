#pragma once

#include "core/model/FileChange.h"

#include <QStyledItemDelegate>

namespace gitease::ui {

// Draws a colored plain-language badge ("New", "Edited", ...) in front of each changed file.
class ChangedFilesDelegate final : public QStyledItemDelegate {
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
