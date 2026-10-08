#include "ui/components/KeepSelection.h"

#include "core/model/FileTreeModel.h"

#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QStringList>

#include <memory>

namespace gitease::ui {

void keepSelectionAcrossRebuilds(QAbstractItemView *view, core::FileTreeModel *model)
{
    auto picked = std::make_shared<QStringList>();
    QObject::connect(model, &QAbstractItemModel::modelAboutToBeReset, view, [view, picked] {
        picked->clear();
        if (!view->selectionModel())
            return;
        for (const QModelIndex &index : view->selectionModel()->selectedRows())
            picked->append(index.data(core::FileTreeModel::PathRole).toString());
    });
    QObject::connect(model, &QAbstractItemModel::modelReset, view, [view, model, picked] {
        QItemSelectionModel *selection = view->selectionModel();
        if (!selection || picked->size() < 2)
            return; // one row: the view's own handler already put the current one back
        for (const QString &path : std::as_const(*picked)) {
            const QModelIndex index = model->indexForPath(path);
            if (index.isValid() && !selection->isSelected(index))
                selection->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
        picked->clear();
    });
}

} // namespace gitease::ui
