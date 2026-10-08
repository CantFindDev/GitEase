#pragma once

class QAbstractItemView;

namespace gitease::core {
class FileTreeModel;
}

namespace gitease::ui {

/// Keeps every picked row of `view` picked when `model` is rebuilt (a refresh with new files, sorting
/// by size or date, grouping), not just the current one. Call it after the view's own reaction to a
/// rebuild is connected, so the rows are added back on top of the current row it chose.
void keepSelectionAcrossRebuilds(QAbstractItemView *view, core::FileTreeModel *model);

} // namespace gitease::ui
