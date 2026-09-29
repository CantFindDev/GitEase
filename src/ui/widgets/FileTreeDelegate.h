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

    /// Plain rows, as in a file browser, instead of a card per file: only hover and selection are
    /// drawn behind a row. The File tree uses it; Changed files keeps its cards.
    void setPlainRows(bool plain) { m_plainRows = plain; }

    static QString badgeText(core::ChangeKind kind);
    static QString longDescription(core::ChangeKind kind);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                     const QModelIndex &index) override;

signals:
    /// The Decide… button on a file both sides changed was pressed; `globalPosition` is under the button.
    void decideRequested(const QModelIndex &index, const QPoint &globalPosition);

private:
    /// Where the Decide… button of a file both sides changed sits in `rowRect`.
    static QRect decideButtonRect(const QRect &rowRect, const QFont &font);
    // The picture for `repoRelativePath` at `size`, or a null pixmap when it isn't one, is too big,
    // or can't be read. Thumbnails are remembered, because a row is repainted constantly.
    QPixmap thumbnail(const QString &repoRelativePath, int size) const;

    QString m_root;
    bool m_plainRows = false;
    mutable QHash<QString, QPixmap> m_thumbnails;
};

} // namespace gitease::ui
