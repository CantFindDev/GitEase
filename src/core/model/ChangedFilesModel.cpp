#include "core/model/ChangedFilesModel.h"

#include "core/fs/PathUtils.h"

#include <QCoreApplication>

#include <algorithm>

namespace gitease::core {

ChangedFilesModel::ChangedFilesModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void ChangedFilesModel::setFiles(QList<FileChange> files)
{
    std::stable_sort(files.begin(), files.end(), [](const FileChange &a, const FileChange &b) {
        return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
    });
    if (files == m_files)
        return; // avoid resetting selection on refreshes that changed nothing

    beginResetModel();
    m_files = std::move(files);
    endResetModel();
}

int ChangedFilesModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_files.size());
}

QVariant ChangedFilesModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const FileChange &file = m_files.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        return PathUtils::displayPath(file.path);
    case Qt::ToolTipRole:
        if (file.kind == ChangeKind::Renamed)
            return QCoreApplication::translate("ChangedFilesModel", "Renamed from %1")
                .arg(PathUtils::displayPath(file.originalPath));
        return PathUtils::displayPath(file.path);
    case PathRole:
        return file.path;
    case OriginalPathRole:
        return file.originalPath;
    case KindRole:
        return int(file.kind);
    default:
        return {};
    }
}

QHash<int, QByteArray> ChangedFilesModel::roleNames() const
{
    QHash<int, QByteArray> names = QAbstractListModel::roleNames();
    names.insert(PathRole, "path");
    names.insert(OriginalPathRole, "originalPath");
    names.insert(KindRole, "kind");
    return names;
}

} // namespace gitease::core
