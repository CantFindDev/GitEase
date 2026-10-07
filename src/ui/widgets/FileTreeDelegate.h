#pragma once

#include "core/model/FileBadges.h"
#include "core/model/FileChange.h"

#include <QHash>
#include <QPixmap>
#include "ui/components/RowDelegateBase.h"

namespace gitease::core {
class FileTreeModel;
}

namespace gitease::ui {

// Rows of a FileTreeModel: folders with an icon and file count, files with a colored
// plain-language badge ("New", "Edited", ...). Checkboxes come from the platform style.
class FileTreeDelegate final : public RowDelegateBase {
    Q_OBJECT
public:
    using RowDelegateBase::RowDelegateBase;

    // Where the project is on disk. With it, a row showing a picture shows the picture itself
    // instead of a generic icon; without it, everything falls back to icons.
    void setRepositoryRoot(const QString &root);

    /// Plain rows, as in a file browser, instead of a card per file: only hover and selection are
    /// drawn behind a row. The File tree uses it; Changed files keeps its cards.
    void setPlainRows(bool plain) { m_plainRows = plain; }

    /// Where the Size and Reserved columns sit in a row, by their left and right edges; an empty
    /// range for a column the row leaves out. FileTableHeader lines its names up with the same numbers.
    struct Columns {
        int sizeLeft = 0, sizeRight = -1;
        int reservedLeft = 0, reservedRight = -1;
        int modifiedLeft = 0, modifiedRight = -1;
        int locationLeft = 0, locationRight = -1;
        bool hasSize() const { return sizeRight >= sizeLeft; }
        bool hasReserved() const { return reservedRight >= reservedLeft; }
        bool hasModified() const { return modifiedRight >= modifiedLeft; }
        bool hasLocation() const { return locationRight >= locationLeft; }
    };
    /// The columns of a row spanning `rowRect` in a list backed by `model` (nullptr for none). The
    /// Reserved column holds the clickable lock while the model offers reserving.
    static Columns columnsFor(const QRect &rowRect, const core::FileTreeModel *model);

    /// What a file row's badges are drawn from (core::badgesFor).
    static core::FileFacts factsOf(const QModelIndex &index);
    /// How wide the pill naming who reserved a file is drawn: the name, at most a size column wide.
    static int namePillWidth(const QString &name);
    /// How wide `badges` are drawn after a name, so the name can elide before any badge is cut.
    static int badgeRowWidth(const QList<core::FileBadge> &badges);
    /// Draws `badges` left to right from `rect`'s left edge, centred in its height. A file someone
    /// else reserved shows the lock and a pill with their name, both in that person's colour.
    static void paintBadges(QPainter &painter, const QRect &rect, const QList<core::FileBadge> &badges);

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
    /// The lock of a file nobody reserved, or the person's own reservation, was clicked.
    void reserveRequested(const QString &path);

private:
    /// Where the Decide… button of a file both sides changed sits in `rowRect`.
    static QRect decideButtonRect(const QRect &rowRect, const QFont &font);
    /// Where the clickable lock of a reservable file sits in `rowRect`; empty when the row has none.
    static QRect lockRect(const QRect &rowRect, const QModelIndex &index);
    /// Draws the lock of a reservable file: open and muted when nobody reserved it (brighter while
    /// the pointer is over the row), closed in the owner's colour when somebody did.
    static void paintLock(QPainter &painter, const QRect &slot, const QModelIndex &index, bool rowHovered, bool slotHovered);
    /// The thumbnail for `repoRelativePath` at `size` logical pixels from ThumbnailService, or a null
    /// pixmap while it is being made or when the file has none; the view repaints when one arrives.
    QPixmap thumbnail(const QString &repoRelativePath, int size) const;
    /// The icon for a row without a picture: an Unreal asset's own kind once known, else its file kind.
    QString iconFor(const QString &repoRelativePath) const;

    QString m_root;
    bool m_plainRows = false;
    mutable bool m_listening = false; ///< connected to ThumbnailService::ready
};

} // namespace gitease::ui
