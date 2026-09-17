#pragma once

#include "core/model/FileChange.h"

#include <QAbstractListModel>
#include <QSet>

namespace gitease::core {

// Changed files with a checkbox each. Checked files go into the next snapshot, so the
// checkboxes replace Git's staging area. New files start checked; choices survive refreshes.
class ChangedFilesModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        PathRole = Qt::UserRole + 1, // repo-relative path
        OriginalPathRole,
        KindRole,                    // ChangeKind as int
    };

    explicit ChangedFilesModel(QObject *parent = nullptr);

    void setFiles(QList<FileChange> files);
    const QList<FileChange> &files() const { return m_files; }
    const FileChange *fileAt(int row) const;

    QList<FileChange> checkedFiles() const;
    int checkedCount() const;
    void setAllChecked(bool checked);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void checkedCountChanged();

private:
    QList<FileChange> m_files;
    QSet<QString> m_unchecked; // by path, so the choice survives refreshes
};

} // namespace gitease::core
