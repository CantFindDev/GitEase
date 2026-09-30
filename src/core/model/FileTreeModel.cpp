#include "core/model/FileTreeModel.h"
#include "core/i18n/Localization.h"

#include "core/fs/PathUtils.h"

#include <QCoreApplication>

#include <algorithm>

namespace gitease::core {
namespace {

/// The word a screen reader says for what happened to a file.
QString stateWord(ChangeKind kind)
{
    switch (kind) {
    case ChangeKind::New:
        return L(QStringLiteral("files.a11y.state.new"));
    case ChangeKind::Modified:
        return L(QStringLiteral("files.a11y.state.modified"));
    case ChangeKind::Deleted:
        return L(QStringLiteral("files.a11y.state.deleted"));
    case ChangeKind::Renamed:
        return L(QStringLiteral("files.a11y.state.renamed"));
    case ChangeKind::Conflicted:
        return L(QStringLiteral("files.a11y.state.conflicted"));
    }
    return {};
}

// The heading a group of files sits under when the list is grouped by what happened to them.
QString groupName(ChangeKind kind)
{
    switch (kind) {
    case ChangeKind::New:
        return L(QStringLiteral("fileTree.groupNew"));
    case ChangeKind::Modified:
        return L(QStringLiteral("fileTree.groupEdited"));
    case ChangeKind::Deleted:
        return L(QStringLiteral("fileTree.groupDeleted"));
    case ChangeKind::Renamed:
        return L(QStringLiteral("fileTree.groupRenamed"));
    case ChangeKind::Conflicted:
        return L(QStringLiteral("fileTree.groupBothChanged"));
    }
    return {};
}

} // namespace

struct FileTreeModel::Node {
    QString name;         // shown text; may be "a/b" for collapsed folders
    QString path;         // full repo-relative path
    int fileIndex = -1;   // index into m_files, or -1 for folders
    Node *parent = nullptr;
    int row = 0;
    int fileCount = 0;    // files in this subtree
    int checkedCount = 0; // checked files in this subtree
    int tickableCount = 0; ///< files in this subtree that may be ticked at all
    int groupKind = -1;   // a heading row in the ByChange shape: the ChangeKind it gathers
    std::vector<std::unique_ptr<Node>> children;

    bool isFolder() const { return fileIndex < 0; }
};

FileTreeModel::FileTreeModel(bool checkable, QObject *parent)
    : QAbstractItemModel(parent)
    , m_checkable(checkable)
    , m_root(std::make_unique<Node>())
{
}

FileTreeModel::~FileTreeModel() = default;

void FileTreeModel::setLocks(QHash<QString, QString> ownerByPath, QSet<QString> mine)
{
    if (ownerByPath == m_lockOwners && mine == m_myLocks)
        return;
    m_lockOwners = std::move(ownerByPath);
    m_myLocks = std::move(mine);
    if (!m_root)
        return;
    updateCounts(m_root.get());
    emitChangedRecursively(m_root.get());
    emit checkedCountChanged();
}

int FileTreeModel::tickableCount() const
{
    return int(std::count_if(m_files.cbegin(), m_files.cend(), [this](const FileChange &file) { return isTickable(file.path); }));
}

bool FileTreeModel::isTickable(const QString &path) const
{
    return !m_lockOwners.contains(path) || m_myLocks.contains(path);
}

void FileTreeModel::setUnmarked(QSet<QString> paths)
{
    if (paths == m_unmarked)
        return;
    m_unmarked = std::move(paths);
    if (m_root)
        emitChangedRecursively(m_root.get());
}

void FileTreeModel::setSizes(QHash<QString, qint64> bytesByPath)
{
    if (bytesByPath == m_sizes)
        return;
    m_sizes = std::move(bytesByPath);
    if (m_root)
        emitChangedRecursively(m_root.get());
}

void FileTreeModel::setStoredSeparately(QSet<QString> paths)
{
    if (paths == m_storedSeparately)
        return;
    m_storedSeparately = std::move(paths);
    if (m_root)
        emitChangedRecursively(m_root.get());
}

void FileTreeModel::setFilter(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed == m_filter)
        return;
    m_filter = trimmed;
    beginResetModel();
    rebuild();
    endResetModel();
}

void FileTreeModel::setGrouping(Grouping grouping)
{
    if (grouping == m_grouping)
        return;
    m_grouping = grouping;
    beginResetModel();
    rebuild();
    endResetModel();
}

int FileTreeModel::visibleFileCount() const
{
    return m_root ? m_root->fileCount : 0;
}

void FileTreeModel::setFiles(QList<FileChange> files)
{
    std::stable_sort(files.begin(), files.end(), [](const FileChange &a, const FileChange &b) {
        return a.path.compare(b.path, Qt::CaseInsensitive) < 0;
    });

    // Forget choices for files that are no longer in the list.
    QSet<QString> present;
    for (const FileChange &file : std::as_const(files))
        present.insert(file.path);
    const int checkedBefore = checkedCount();
    m_unchecked.intersect(present);

    if (files == m_files) {
        if (checkedCount() != checkedBefore) {
            updateCounts(m_root.get());
            emitChangedRecursively(m_root.get());
            emit checkedCountChanged();
        }
        return;
    }

    const bool samePaths = files.size() == m_files.size()
        && std::equal(files.cbegin(), files.cend(), m_files.cbegin(),
                      [](const FileChange &a, const FileChange &b) { return a.path == b.path; });
    m_files = std::move(files);
    if (samePaths) {
        // Same rows, different details: update in place so expansion and selection stay put.
        updateCounts(m_root.get());
        emitChangedRecursively(m_root.get());
    } else {
        beginResetModel();
        rebuild();
        endResetModel();
    }
    emit checkedCountChanged();
}

void FileTreeModel::rebuild()
{
    m_root = std::make_unique<Node>();

    if (m_grouping != Grouping::Folders) {
        rebuildWithoutFolders();
        return;
    }

    for (int i = 0; i < m_files.size(); ++i) {
        if (!passesFilter(m_files.at(i)))
            continue;
        const QStringList parts = m_files.at(i).path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        Node *folder = m_root.get();
        QString folderPath;
        for (int p = 0; p + 1 < parts.size(); ++p) {
            folderPath = folderPath.isEmpty() ? parts.at(p) : folderPath + QLatin1Char('/') + parts.at(p);
            auto it = std::find_if(folder->children.begin(), folder->children.end(), [&](const auto &child) {
                return child->isFolder() && child->name == parts.at(p);
            });
            if (it == folder->children.end()) {
                auto child = std::make_unique<Node>();
                child->name = parts.at(p);
                child->path = folderPath;
                child->parent = folder;
                folder->children.push_back(std::move(child));
                it = std::prev(folder->children.end());
            }
            folder = it->get();
        }
        auto leaf = std::make_unique<Node>();
        leaf->name = parts.isEmpty() ? m_files.at(i).path : parts.last();
        leaf->path = m_files.at(i).path;
        leaf->fileIndex = i;
        leaf->parent = folder;
        folder->children.push_back(std::move(leaf));
    }

    // Collapse chains of single folders and order children: folders first, then files, by name.
    const auto tidy = [](Node *node, const auto &self) -> void {
        for (auto &child : node->children) {
            while (child->isFolder() && child->children.size() == 1 && child->children.front()->isFolder()) {
                std::unique_ptr<Node> only = std::move(child->children.front());
                child->name += QLatin1Char('/') + only->name;
                child->path = only->path;
                child->children = std::move(only->children);
                for (auto &grandchild : child->children)
                    grandchild->parent = child.get();
            }
            self(child.get(), self);
        }
        std::stable_sort(node->children.begin(), node->children.end(), [](const auto &a, const auto &b) {
            if (a->isFolder() != b->isFolder())
                return a->isFolder();
            return a->name.compare(b->name, Qt::CaseInsensitive) < 0;
        });
        for (int row = 0; row < int(node->children.size()); ++row)
            node->children[row]->row = row;
    };
    tidy(m_root.get(), tidy);
    updateCounts(m_root.get());
}

bool FileTreeModel::passesFilter(const FileChange &file) const
{
    if (m_filter.isEmpty())
        return true;
    // The whole path, so typing a folder's name finds everything inside it.
    return file.path.contains(m_filter, Qt::CaseInsensitive)
        || file.originalPath.contains(m_filter, Qt::CaseInsensitive);
}

// One row per file: either all in a row (Flat) or under a heading per kind of change (ByChange).
void FileTreeModel::rebuildWithoutFolders()
{
    const auto addLeaf = [this](Node *parent, int fileIndex) {
        auto leaf = std::make_unique<Node>();
        leaf->name = m_files.at(fileIndex).path;
        leaf->path = m_files.at(fileIndex).path;
        leaf->fileIndex = fileIndex;
        leaf->parent = parent;
        leaf->row = int(parent->children.size());
        parent->children.push_back(std::move(leaf));
    };

    if (m_grouping == Grouping::Flat) {
        for (int i = 0; i < m_files.size(); ++i) {
            if (passesFilter(m_files.at(i)))
                addLeaf(m_root.get(), i);
        }
        updateCounts(m_root.get());
        return;
    }

    // Headings in the order a person reads them, and only the ones that have something in them.
    const ChangeKind order[] = {ChangeKind::Conflicted, ChangeKind::New, ChangeKind::Modified,
                                ChangeKind::Renamed, ChangeKind::Deleted};
    for (ChangeKind kind : order) {
        Node *group = nullptr;
        for (int i = 0; i < m_files.size(); ++i) {
            if (m_files.at(i).kind != kind || !passesFilter(m_files.at(i)))
                continue;
            if (!group) {
                auto heading = std::make_unique<Node>();
                heading->groupKind = int(kind);
                heading->parent = m_root.get();
                heading->row = int(m_root->children.size());
                m_root->children.push_back(std::move(heading));
                group = m_root->children.back().get();
            }
            addLeaf(group, i);
        }
    }
    updateCounts(m_root.get());
}

void FileTreeModel::updateCounts(Node *node)
{
    if (!node->isFolder()) {
        node->fileCount = 1;
        node->tickableCount = isTickable(node->path) ? 1 : 0;
        node->checkedCount = node->tickableCount > 0 && !m_unchecked.contains(node->path) ? 1 : 0;
        return;
    }
    node->fileCount = 0;
    node->checkedCount = 0;
    node->tickableCount = 0;
    for (auto &child : node->children) {
        updateCounts(child.get());
        node->fileCount += child->fileCount;
        node->checkedCount += child->checkedCount;
        node->tickableCount += child->tickableCount;
    }
}

FileTreeModel::Node *FileTreeModel::nodeFor(const QModelIndex &index) const
{
    return index.isValid() ? static_cast<Node *>(index.internalPointer()) : m_root.get();
}

QModelIndex FileTreeModel::indexFor(const Node *node) const
{
    return node == m_root.get() || !node ? QModelIndex() : createIndex(node->row, 0, node);
}

const FileChange *FileTreeModel::fileAt(const QModelIndex &index) const
{
    const Node *node = index.isValid() ? nodeFor(index) : nullptr;
    return node && !node->isFolder() ? &m_files.at(node->fileIndex) : nullptr;
}

QModelIndex FileTreeModel::indexForPath(const QString &filePath) const
{
    // Walked rather than jumped into: a heading row has no path of its own, and a flat list has no
    // folders to walk down, so every shape is searched the same way.
    const auto find = [&](const Node *node, const auto &self) -> const Node * {
        for (const auto &child : node->children) {
            if (!child->isFolder() && child->path == filePath)
                return child.get();
            if (child->isFolder()) {
                if (const Node *found = self(child.get(), self))
                    return found;
            }
        }
        return nullptr;
    };
    return indexFor(find(m_root.get(), find));
}

void FileTreeModel::collectFiles(const Node *node, QList<int> &fileIndexes) const
{
    if (!node->isFolder()) {
        fileIndexes.append(node->fileIndex);
        return;
    }
    for (const auto &child : node->children)
        collectFiles(child.get(), fileIndexes);
}

QList<FileChange> FileTreeModel::filesUnder(const QModelIndex &index) const
{
    QList<int> indexes;
    collectFiles(nodeFor(index), indexes);
    QList<FileChange> result;
    for (int i : std::as_const(indexes))
        result.append(m_files.at(i));
    return result;
}

QList<FileChange> FileTreeModel::checkedFiles() const
{
    QList<FileChange> checked;
    for (const FileChange &file : m_files) {
        if (!m_unchecked.contains(file.path) && isTickable(file.path))
            checked.append(file);
    }
    return checked;
}

int FileTreeModel::checkedCount() const
{
    return int(std::count_if(m_files.cbegin(), m_files.cend(),
                             [this](const FileChange &file) {
                                 return !m_unchecked.contains(file.path) && isTickable(file.path);
                             }));
}

void FileTreeModel::setCheckable(bool checkable)
{
    beginResetModel();
    m_checkable = checkable;
    m_unchecked.clear();
    updateCounts(m_root.get());
    endResetModel();
    emit checkedCountChanged();
}

void FileTreeModel::setAllChecked(bool checked)
{
    // What is on screen is what the box above the list is about: with a search typed in, ticking it
    // must not quietly tick files the person cannot see.
    for (const FileChange &file : std::as_const(m_files)) {
        if (!passesFilter(file))
            continue;
        if (checked)
            m_unchecked.remove(file.path);
        else
            m_unchecked.insert(file.path);
    }
    updateCounts(m_root.get());
    emitChangedRecursively(m_root.get());
    emit checkedCountChanged();
}

void FileTreeModel::emitChangedRecursively(const Node *node)
{
    if (node->children.empty())
        return;
    const QModelIndex parentIndex = indexFor(node);
    emit dataChanged(index(0, 0, parentIndex), index(int(node->children.size()) - 1, 0, parentIndex));
    for (const auto &child : node->children)
        emitChangedRecursively(child.get());
}

QModelIndex FileTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    const Node *node = nodeFor(parent);
    if (column != 0 || row < 0 || row >= int(node->children.size()))
        return {};
    return createIndex(row, 0, node->children[row].get());
}

QModelIndex FileTreeModel::parent(const QModelIndex &child) const
{
    return child.isValid() ? indexFor(nodeFor(child)->parent) : QModelIndex();
}

int FileTreeModel::rowCount(const QModelIndex &parent) const
{
    return parent.column() > 0 ? 0 : int(nodeFor(parent)->children.size());
}

int FileTreeModel::columnCount(const QModelIndex &) const
{
    return 1;
}

QVariant FileTreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const Node *node = nodeFor(index);
    const FileChange *file = node->isFolder() ? nullptr : &m_files.at(node->fileIndex);

    switch (role) {
    case Qt::AccessibleTextRole:
        if (!file)
            return PathUtils::displayPath(node->name);
        return L(QStringLiteral("files.a11y.name"), {{QStringLiteral("name"), node->name}, {QStringLiteral("state"), stateWord(file->kind)}});
    case Qt::AccessibleDescriptionRole: {
        if (!file)
            return {};
        QStringList parts;
        if (file->path.contains(QLatin1Char('/')))
            parts << L(QStringLiteral("files.a11y.inFolder"), {{QStringLiteral("folder"), file->path.section(QLatin1Char('/'), 0, -2)}});
        if (const auto owner = m_lockOwners.constFind(file->path); owner != m_lockOwners.constEnd())
            parts << L(QStringLiteral("files.a11y.reservedBy"), {{QStringLiteral("person"), *owner}});
        if (m_storedSeparately.contains(file->path))
            parts << L(QStringLiteral("files.a11y.storedAlongside"));
        if (m_checkable)
            parts << L(m_unchecked.contains(file->path) ? QStringLiteral("files.a11y.notTicked") : QStringLiteral("files.a11y.ticked"));
        return parts.join(QStringLiteral(", "));
    }
    case Qt::DisplayRole:
        if (node->groupKind >= 0)
            return groupName(ChangeKind(node->groupKind));
        return PathUtils::displayPath(node->name);
    case Qt::ToolTipRole:
        if (file && file->kind == ChangeKind::Renamed)
            return L(QStringLiteral("changes.renamedFrom"), {{QStringLiteral("file"), PathUtils::displayPath(file->path)}, {QStringLiteral("original"), PathUtils::displayPath(file->originalPath)}});
        return PathUtils::displayPath(node->path);
    case Qt::CheckStateRole:
        if (!m_checkable)
            return {};
        if (node->checkedCount == 0)
            return Qt::Unchecked;
        return node->checkedCount == node->tickableCount ? Qt::Checked : Qt::PartiallyChecked;
    case PathRole:
        return node->path;
    case OriginalPathRole:
        return file ? file->originalPath : QString();
    case KindRole:
        return file && !m_unmarked.contains(file->path) ? QVariant(int(file->kind)) : QVariant();
    case IsFolderRole:
        return node->isFolder();
    case FileCountRole:
        return node->fileCount;
    case LockOwnerRole:
        return file ? m_lockOwners.value(file->path) : QString();
    case StoredSeparatelyRole:
        return file && m_storedSeparately.contains(file->path);
    case LockIsMineRole:
        return file && m_myLocks.contains(file->path);
    case TickableRole:
        return node->tickableCount > 0;
    case SizeRole: {
        const auto size = file ? m_sizes.constFind(file->path) : m_sizes.constEnd();
        return size != m_sizes.constEnd() ? QVariant(*size) : QVariant();
    }
    default:
        return {};
    }
}

bool FileTreeModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!m_checkable || role != Qt::CheckStateRole || !index.isValid() || nodeFor(index)->tickableCount == 0)
        return false;

    // A partially ticked folder becomes fully ticked when clicked.
    const bool check = value.value<Qt::CheckState>() != Qt::Unchecked;
    QList<int> indexes;
    collectFiles(nodeFor(index), indexes);
    for (int i : std::as_const(indexes)) {
        if (check)
            m_unchecked.remove(m_files.at(i).path);
        else
            m_unchecked.insert(m_files.at(i).path);
    }
    updateCounts(m_root.get());

    // The row, everything inside it and every folder above it may show a different tick now.
    for (const Node *ancestor = nodeFor(index); ancestor && ancestor != m_root.get(); ancestor = ancestor->parent)
        emit dataChanged(indexFor(ancestor), indexFor(ancestor), {Qt::CheckStateRole});
    emitChangedRecursively(nodeFor(index));
    emit checkedCountChanged();
    return true;
}

Qt::ItemFlags FileTreeModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags result = QAbstractItemModel::flags(index);
    if (m_checkable && index.isValid() && nodeFor(index)->tickableCount > 0)
        result |= Qt::ItemIsUserCheckable;
    return result;
}

QHash<int, QByteArray> FileTreeModel::roleNames() const
{
    QHash<int, QByteArray> names = QAbstractItemModel::roleNames();
    names.insert(PathRole, "path");
    names.insert(OriginalPathRole, "originalPath");
    names.insert(KindRole, "kind");
    names.insert(IsFolderRole, "isFolder");
    names.insert(FileCountRole, "fileCount");
    names.insert(LockOwnerRole, "lockOwner");
    names.insert(LockIsMineRole, "lockIsMine");
    return names;
}

} // namespace gitease::core
