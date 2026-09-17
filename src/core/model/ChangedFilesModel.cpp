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

    // Forget choices for files that are no longer changed.
    QSet<QString> stillChanged;
    for (const FileChange &file : std::as_const(files))
        stillChanged.insert(file.path);
    const int checkedBefore = checkedCount();
    m_unchecked.intersect(stillChanged);

    if (files == m_files) {
        if (checkedCount() != checkedBefore)
            emit checkedCountChanged();
        return;
    }

    const bool samePaths = files.size() == m_files.size()
        && std::equal(files.cbegin(), files.cend(), m_files.cbegin(),
                      [](const FileChange &a, const FileChange &b) { return a.path == b.path; });
    if (samePaths) {
        // Same rows, different details: update in place so selection and scrolling stay put.
        m_files = std::move(files);
        emit dataChanged(index(0), index(int(m_files.size()) - 1));
    } else {
        beginResetModel();
        m_files = std::move(files);
        endResetModel();
    }
    emit checkedCountChanged();
}

const FileChange *ChangedFilesModel::fileAt(int row) const
{
    return row >= 0 && row < m_files.size() ? &m_files.at(row) : nullptr;
}

QList<FileChange> ChangedFilesModel::checkedFiles() const
{
    QList<FileChange> checked;
    for (const FileChange &file : m_files) {
        if (!m_unchecked.contains(file.path))
            checked.append(file);
    }
    return checked;
}

int ChangedFilesModel::checkedCount() const
{
    return int(std::count_if(m_files.cbegin(), m_files.cend(),
                             [this](const FileChange &file) { return !m_unchecked.contains(file.path); }));
}

void ChangedFilesModel::setAllChecked(bool checked)
{
    if (checked) {
        m_unchecked.clear();
    } else {
        for (const FileChange &file : std::as_const(m_files))
            m_unchecked.insert(file.path);
    }
    if (!m_files.isEmpty())
        emit dataChanged(index(0), index(int(m_files.size()) - 1), {Qt::CheckStateRole});
    emit checkedCountChanged();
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
    case Qt::CheckStateRole:
        return m_unchecked.contains(file.path) ? Qt::Unchecked : Qt::Checked;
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

bool ChangedFilesModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::CheckStateRole
        || !checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return false;

    const QString &path = m_files.at(index.row()).path;
    if (value.value<Qt::CheckState>() == Qt::Checked)
        m_unchecked.remove(path);
    else
        m_unchecked.insert(path);
    emit dataChanged(index, index, {Qt::CheckStateRole});
    emit checkedCountChanged();
    return true;
}

Qt::ItemFlags ChangedFilesModel::flags(const QModelIndex &index) const
{
    return QAbstractListModel::flags(index) | Qt::ItemIsUserCheckable;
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
