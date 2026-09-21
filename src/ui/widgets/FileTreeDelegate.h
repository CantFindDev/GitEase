#pragma once

#include "core/model/FileChange.h"

#include <QHash>
#include <QPixmap>
#include <QStyledItemDelegate>

namespace gitease::ui {

// Rows of a FileTreeModel: folders with an icon and file count, files with a colored
// plain-language badge ("New", "Edited", ...). Checkboxes come from the platform style.
class FileTreeDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    // Where the project is on disk. With it, a row showing a picture shows the picture itself
    // instead of a generic icon; without it, everything falls back to icons.
    void setRepositoryRoot(const QString &root);

    static QString badgeText(core::ChangeKind kind);
    static QString longDescription(core::ChangeKind kind);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;

private:
    // The picture for `repoRelativePath` at `size`, or a null pixmap when it isn't one, is too big,
    // or can't be read. Thumbnails are remembered, because a row is repainted constantly.
    QPixmap thumbnail(const QString &repoRelativePath, int size) const;

    QString m_root;
    mutable QHash<QString, QPixmap> m_thumbnails;
};

} // namespace gitease::ui
