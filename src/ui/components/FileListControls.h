#pragma once

#include "core/model/FileTreeModel.h"

#include <QObject>

class QAbstractItemView;
class QBoxLayout;
class QListView;
class QSlider;
class QToolButton;
class QTreeView;

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class FileTileDelegate;
class SegmentedToggle;

/// How a file list is arranged, the same in every screen that lists files (Changed files, a
/// snapshot's files, File tree): a Group by menu, a List / Grid toggle, the grid's card size, and
/// the grid itself, which shares the rows' model and selection. The choices are remembered.
class FileListControls final : public QObject {
    Q_OBJECT
public:
    /// Controls for `rows` showing `model`; `rowsFrame` is what holds the rows (hidden for the grid).
    FileListControls(QTreeView *rows, QWidget *rowsFrame, core::FileTreeModel &model, app::AppSettings &settings,
                     QWidget *parent);

    /// Puts the slider, the Group by button and the List / Grid toggle at the end of `toolbar`.
    void addTo(QBoxLayout *toolbar);
    /// The grid, for the screen's layout: it goes where the rows are.
    QListView *grid() const { return m_grid; }
    bool showingGrid() const;
    /// Where the files live, for the grid's pictures; empty shows kind icons only.
    void setRepositoryRoot(const QString &root);
    /// Shows the rows or the grid, whichever is chosen, or neither when the list is not shown.
    void setListShown(bool shown);
    /// Greys out the Group by button and the toggle while there is nothing to arrange.
    void setEnabled(bool enabled);

signals:
    /// The grouping or the view changed: the screen refreshes its counts and expands its folders.
    void arrangementChanged();
    /// A right-click in the grid at `position`, in `view`'s viewport.
    void contextMenuRequested(QAbstractItemView *view, const QPoint &position);

private:
    /// Shows the grid (true) or the rows, and remembers it.
    void setGrid(bool grid);
    /// Fills the Group by menu with the groupings, the one in use ticked.
    void rebuildGroupMenu();

    QTreeView *m_rows;
    QWidget *m_rowsFrame;
    core::FileTreeModel &m_model;
    app::AppSettings &m_settings;
    QToolButton *m_groupBy;
    SegmentedToggle *m_view;
    QSlider *m_tileSize;
    QListView *m_grid;
    FileTileDelegate *m_tiles;
    core::FileTreeModel::Grouping m_rowGrouping = core::FileTreeModel::Grouping::Folders;
    bool m_listShown = true;
};

} // namespace gitease::ui
