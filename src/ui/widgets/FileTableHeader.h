#pragma once

#include "core/model/FileTreeModel.h"

#include <QWidget>

class QTreeView;

namespace gitease::ui {

/// The row of column names above a file list (docs/ui/05 §1c): Name, Size and Reserved, each a
/// button that sorts the list by it, with an arrow on the one in use. Size and Reserved appear only
/// when the rows show those columns, and line up with them (FileTreeDelegate::columnsFor).
class FileTableHeader final : public QWidget {
    Q_OBJECT
public:
    FileTableHeader(QTreeView *view, core::FileTreeModel &model, QWidget *parent = nullptr);

    /// `view` under its header, with no gap between them, in one widget for a layout to hold.
    static QWidget *withHeader(QTreeView *view, core::FileTreeModel &model, QWidget *parent);
    /// `header` over `view` in one outlined frame, the names on a tinted band; for a screen that keeps its header.
    static QWidget *framed(FileTableHeader *header, QTreeView *view, QWidget *parent);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    class Column;

    /// Sorts by `key`: a second click on the column in use turns the order round; a new column
    /// starts with names A to Z, and sizes and reservations biggest or reserved first.
    void sortBy(core::FileTreeModel::SortKey key);
    /// Puts each name over its column and shows only the columns the rows have.
    void relayout();
    /// Lays the columns out once the current burst of model changes is over: a big list sends a
    /// change for every folder, and measuring after each one froze the window.
    void relayoutSoon();

    QTreeView *m_view;
    core::FileTreeModel &m_model;
    Column *m_name;
    Column *m_size;
    Column *m_reserved;
    Column *m_modified;
    Column *m_location;
    bool m_relayoutQueued = false; ///< relayoutSoon has a relayout waiting for the event loop
};

} // namespace gitease::ui
