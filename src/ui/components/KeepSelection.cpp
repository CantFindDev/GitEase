#include "ui/components/KeepSelection.h"

#include "core/model/FileTreeModel.h"

#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QStringList>

#include <memory>

namespace gitease::ui {

void keepSelectionAcrossRebuilds(QAbstractItemView *view, core::FileTreeModel *model)
{
    // Kept as the pick changes, not read while a rebuild is announced: the model may already be changing.
    auto picked = std::make_shared<QStringList>();
    auto rebuilding = std::make_shared<bool>(false);
    const auto remember = [view, picked, rebuilding] {
        if (*rebuilding || !view->selectionModel())
            return;
        picked->clear();
        for (const QModelIndex &index : view->selectionModel()->selectedRows())
            picked->append(index.data(core::FileTreeModel::PathRole).toString());
    };
    if (view->selectionModel())
        QObject::connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, view, remember);
    QObject::connect(model, &QAbstractItemModel::modelAboutToBeReset, view, [rebuilding] { *rebuilding = true; });
    QObject::connect(model, &QAbstractItemModel::modelReset, view, [view, model, picked, rebuilding, remember] {
        QItemSelectionModel *selection = view->selectionModel();
        const QStringList wanted = *picked;
        if (selection && wanted.size() >= 2) { // one row: the view's own handler already put the current one back
            for (const QString &path : wanted) {
                const QModelIndex index = model->indexForPath(path);
                if (index.isValid() && !selection->isSelected(index))
                    selection->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
        }
        *rebuilding = false;
        remember();
    });
}

} // namespace gitease::ui
