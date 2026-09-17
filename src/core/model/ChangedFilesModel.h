#pragma once

#include "core/model/FileChange.h"

#include <QAbstractListModel>

namespace gitease::core {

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

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    QList<FileChange> m_files;
};

} // namespace gitease::core
