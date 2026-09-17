#pragma once

#include "core/model/FileChange.h"

#include <QAbstractItemModel>
#include <QHash>
#include <QSet>

#include <memory>
#include <vector>

namespace gitease::core {

// Changed files grouped by folder. Used with checkboxes for the next snapshot (the checkboxes
// replace Git's staging area) and read-only for the files of a past snapshot.
// Folders that only contain one folder are shown as one row ("art/characters").
class FileTreeModel final : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Role {
        PathRole = Qt::UserRole + 1, // repo-relative path of the file or folder
        OriginalPathRole,            // files: previous path of a rename
        KindRole,                    // files: ChangeKind as int
        IsFolderRole,
        FileCountRole,               // folders: number of files inside
        LockOwnerRole,               // files: who reserved this file, empty when nobody did
        LockIsMineRole,              // files: true when the reservation is the user's own
    };

    explicit FileTreeModel(bool checkable, QObject *parent = nullptr);
    ~FileTreeModel() override;

    void setFiles(QList<FileChange> files);
    // Who has reserved which file (path -> owner name), and which of those are the user's own.
    void setLocks(QHash<QString, QString> ownerByPath, QSet<QString> mine);
    const QList<FileChange> &files() const { return m_files; }
    bool isCheckable() const { return m_checkable; }

    const FileChange *fileAt(const QModelIndex &index) const; // nullptr for folders
    QModelIndex indexForPath(const QString &filePath) const;
    QList<FileChange> filesUnder(const QModelIndex &index) const; // the file itself, or all inside a folder

    QList<FileChange> checkedFiles() const;
    int checkedCount() const;
    void setAllChecked(bool checked);

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void checkedCountChanged();

private:
    struct Node;

    void rebuild();
    void updateCounts(Node *node);
    Node *nodeFor(const QModelIndex &index) const;
    QModelIndex indexFor(const Node *node) const;
    void collectFiles(const Node *node, QList<int> &fileIndexes) const;
    void emitChangedRecursively(const Node *node);

    bool m_checkable;
    QList<FileChange> m_files;
    QSet<QString> m_unchecked; // by path, so choices survive refreshes
    QHash<QString, QString> m_lockOwners;
    QSet<QString> m_myLocks;
    std::unique_ptr<Node> m_root;
};

} // namespace gitease::core
