#include "core/model/FileTreeModel.h"
#include "core/i18n/Localization.h"

#include "core/fs/PathUtils.h"
#include "core/preview/FmodProject.h"

#include <QCoreApplication>

#include <algorithm>
#include <map>

namespace gitease::core {
namespace {

/// Where grouping by size draws its lines: from here a file is big (as for big-file storage)...
constexpr qint64 kBigFileBytes = 50LL * 1024 * 1024;
/// ...and from here a file is medium rather than small.
constexpr qint64 kMediumFileBytes = 1024 * 1024;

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
    case ChangeKind::LeftOut:
        return L(QStringLiteral("files.a11y.state.leftOut"));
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
    case ChangeKind::LeftOut:
        return L(QStringLiteral("fileTree.groupLeftOut"));
    }
    return {};
}

/// How many digits a run of digits is padded to for sorting, so "Level2" comes before "Level10".
constexpr qsizetype kSortDigits = 12;

/// `name` for sorting: case folded, and every run of digits padded with leading zeros, so names
/// that differ in a number are in number order the way a person reads them.
QString sortKeyFor(const QString &name)
{
    const QString folded = name.toCaseFolded();
    QString key;
    key.reserve(folded.size() + kSortDigits);
    for (qsizetype i = 0; i < folded.size();) {
        if (!folded.at(i).isDigit()) {
            key.append(folded.at(i++));
            continue;
        }
        qsizetype end = i;
        while (end < folded.size() && folded.at(end).isDigit())
            ++end;
        const qsizetype length = end - i;
        if (length < kSortDigits)
            key.append(QString(kSortDigits - length, QLatin1Char('0')));
        key.append(QStringView(folded).mid(i, length));
        i = end;
    }
    return key;
}

} // namespace

struct FileTreeModel::Node {
    QString name;         // shown text; may be "a/b" for collapsed folders
    QString sortKey;      ///< name case-folded once, so sorting compares plain strings
    QString path;         // full repo-relative path
    int fileIndex = -1;   // index into m_files, or -1 for folders
    int leftOutIndex = -1; ///< index into m_leftOut for a left-out row, otherwise -1
    Node *parent = nullptr;
    int row = 0;
    int fileCount = 0;    // files in this subtree
    int checkedCount = 0; // checked files in this subtree
    int tickableCount = 0; ///< files in this subtree that may be ticked at all
    int leftOutCount = 0;  ///< left-out rows in this subtree
    int groupKind = -1;   // a heading row in the ByChange shape: the ChangeKind it gathers
    QString groupIcon;    ///< a heading row of the other groupings: its icon; its words are its name
    bool fmod = false; ///< an FMOD project's Metadata folder: one row, its files hidden inside it
    std::vector<std::unique_ptr<Node>> children;

    bool isFolder() const { return fileIndex < 0 && leftOutIndex < 0; }
    bool isLeftOut() const { return leftOutIndex >= 0; }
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
    if (m_grouping == Grouping::ByReserved) {
        beginResetModel();
        rebuild();
        endResetModel();
        emit checkedCountChanged();
        return;
    }
    updateCounts(m_root.get());
    emitChangedRecursively(m_root.get());
    if (m_sortKey == SortKey::Reserved)
        resort();
    emit checkedCountChanged();
}

int FileTreeModel::tickableCount() const
{
    return int(std::count_if(m_files.cbegin(), m_files.cend(), [this](const FileChange &file) { return isTickable(file.path); }));
}

void FileTreeModel::setReservingOffered(bool offered)
{
    if (offered == m_reservingOffered)
        return;
    m_reservingOffered = offered;
    if (m_root)
        emitChangedRecursively(m_root.get());
}

bool FileTreeModel::isReservable(const QString &path) const
{
    // Any file: the lock server records any path, and saving refuses files others reserved (docs/08).
    return m_reservingOffered && !path.isEmpty();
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

void FileTreeModel::setNoteCounts(QHash<QString, int> countsByPath)
{
    if (countsByPath == m_noteCounts)
        return;
    m_noteCounts = std::move(countsByPath);
    if (m_root)
        emitChangedRecursively(m_root.get());
}

void FileTreeModel::setOtherVersionChanges(const QList<OtherVersionChange> &changes)
{
    QHash<QString, QList<OtherVersionChange>> byPath;
    for (const OtherVersionChange &change : changes)
        byPath[change.path].append(change);
    for (QList<OtherVersionChange> &list : byPath)
        std::stable_sort(list.begin(), list.end(), [](const OtherVersionChange &a, const OtherVersionChange &b) { return a.when > b.when; });
    if (byPath == m_otherVersions)
        return;
    m_otherVersions = std::move(byPath);
    if (m_root)
        emitChangedRecursively(m_root.get());
}

void FileTreeModel::setSizes(QHash<QString, qint64> bytesByPath)
{
    if (bytesByPath == m_sizes)
        return;
    m_sizes = std::move(bytesByPath);
    if (!m_root)
        return;
    if (m_grouping == Grouping::BySize) {
        beginResetModel();
        rebuild();
        endResetModel();
        return;
    }
    emitChangedRecursively(m_root.get());
    if (m_sortKey == SortKey::Size)
        resort();
}

void FileTreeModel::setModifiedTimes(QHash<QString, QDateTime> timesByPath)
{
    if (timesByPath == m_modified)
        return;
    m_modified = std::move(timesByPath);
    if (!m_root)
        return;
    if (m_grouping == Grouping::ByDate) {
        beginResetModel();
        rebuild();
        endResetModel();
        return;
    }
    emitChangedRecursively(m_root.get());
    if (m_sortKey == SortKey::Modified)
        resort();
}

void FileTreeModel::setSort(SortKey key, Qt::SortOrder order)
{
    if (key == m_sortKey && order == m_sortOrder)
        return;
    m_sortKey = key;
    m_sortOrder = order;
    if (m_root)
        resort();
}

bool FileTreeModel::before(const Node &a, const Node &b) const
{
    if (a.isFolder() != b.isFolder())
        return a.isFolder();
    const bool descending = m_sortOrder == Qt::DescendingOrder;
    const int byName = a.sortKey.compare(b.sortKey);
    if (a.isFolder() || m_sortKey == SortKey::Name)
        return descending && m_sortKey == SortKey::Name ? byName > 0 : byName < 0;

    int byKey = 0;
    if (m_sortKey == SortKey::Size) {
        const qint64 left = m_sizes.value(a.path, -1);
        const qint64 right = m_sizes.value(b.path, -1);
        byKey = left < right ? -1 : left > right ? 1 : 0;
    } else if (m_sortKey == SortKey::Modified) {
        const QDateTime left = m_modified.value(a.path);
        const QDateTime right = m_modified.value(b.path);
        byKey = left < right ? -1 : right < left ? 1 : 0;
    } else if (m_sortKey == SortKey::Location) {
        byKey = sortKeyFor(a.path.section(QLatin1Char('/'), 0, -2)).compare(sortKeyFor(b.path.section(QLatin1Char('/'), 0, -2)));
    } else {
        const auto rank = [this](const QString &path) {
            return !m_lockOwners.contains(path) ? 0 : m_myLocks.contains(path) ? 1 : 2;
        };
        byKey = rank(a.path) - rank(b.path);
        if (byKey == 0)
            byKey = m_lockOwners.value(a.path).compare(m_lockOwners.value(b.path), Qt::CaseInsensitive);
    }
    if (byKey != 0)
        return descending ? byKey > 0 : byKey < 0;
    return byName < 0;
}

void FileTreeModel::foldFmodProjects(QHash<QString, Node *> &folders)
{
    QStringList paths;
    for (const FileChange &file : std::as_const(m_files))
        paths.append(file.path);
    for (const QString &metadata : FmodProjects::metadataFolders(paths)) {
        Node *fold = folders.value(metadata);
        if (!fold)
            continue; // only the .fspro changed: it stays an ordinary file
        fold->fmod = true;
        // The project's .fspro beside the Metadata folder goes inside the row too.
        Node *project = fold->parent;
        for (auto it = project->children.begin(); it != project->children.end();) {
            Node *child = it->get();
            if (child->isFolder() || child->isLeftOut() || FmodProjects::metadataFolderOf(child->path, {metadata}).isEmpty()) {
                ++it;
                continue;
            }
            child->parent = fold;
            fold->children.push_back(std::move(*it));
            it = project->children.erase(it);
        }
    }
}

void FileTreeModel::gatherFmodRows(Node *node)
{
    QStringList paths;
    for (const FileChange &file : std::as_const(m_files))
        paths.append(file.path);
    const QStringList folders = FmodProjects::metadataFolders(paths);
    if (folders.isEmpty())
        return;
    const auto gather = [&](Node *parent, const auto &self) -> void {
        QHash<QString, Node *> rows;
        for (auto it = parent->children.begin(); it != parent->children.end();) {
            Node *child = it->get();
            if (child->isFolder()) {
                self(child, self);
                ++it;
                continue;
            }
            const QString folder = child->isLeftOut() ? QString() : FmodProjects::metadataFolderOf(child->path, folders);
            if (folder.isEmpty()) {
                ++it;
                continue;
            }
            Node *row = rows.value(folder);
            if (!row) {
                // The project's row takes the place of its first file.
                auto made = std::make_unique<Node>();
                made->name = folder;
                made->path = folder;
                made->fmod = true;
                made->parent = parent;
                row = made.get();
                rows.insert(folder, row);
                std::unique_ptr<Node> first = std::move(*it);
                *it = std::move(made);
                first->parent = row;
                row->children.push_back(std::move(first));
                ++it;
                continue;
            }
            std::unique_ptr<Node> moved = std::move(*it);
            it = parent->children.erase(it);
            moved->parent = row;
            row->children.push_back(std::move(moved));
        }
    };
    gather(node, gather);
}

void FileTreeModel::nestMetaFiles(Node *node)
{
    if (node->fmod)
        return;
    static const QLatin1StringView meta(".meta");
    QHash<QString, Node *> files;
    for (auto &child : node->children) {
        if (child->isFolder())
            nestMetaFiles(child.get());
        else if (!child->isLeftOut())
            files.insert(child->name, child.get());
    }
    for (auto it = node->children.begin(); it != node->children.end();) {
        Node *child = it->get();
        Node *owner = !child->isFolder() && !child->isLeftOut() && child->name.endsWith(meta, Qt::CaseInsensitive)
                          ? files.value(child->name.chopped(meta.size()))
                          : nullptr;
        if (!owner || owner == child) {
            ++it;
            continue;
        }
        child->parent = owner;
        owner->children.push_back(std::move(*it));
        it = node->children.erase(it);
    }
}

void FileTreeModel::sortChildren(Node *node)
{
    // Group headings stay in reading order; only what is under them is sorted.
    const bool headings = node == m_root.get() && m_grouping != Grouping::Folders && m_grouping != Grouping::Flat;
    for (auto &child : node->children) {
        if (child->sortKey.isEmpty())
            child->sortKey = sortKeyFor(child->name);
    }
    if (!headings) {
        std::stable_sort(node->children.begin(), node->children.end(),
                         [this](const auto &a, const auto &b) { return before(*a, *b); });
    }
    for (int row = 0; row < int(node->children.size()); ++row) {
        node->children[row]->row = row;
        sortChildren(node->children[row].get());
    }
}

void FileTreeModel::resort()
{
    emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
    const QModelIndexList previous = persistentIndexList();
    QList<const Node *> nodes;
    nodes.reserve(previous.size());
    for (const QModelIndex &index : previous)
        nodes.append(nodeFor(index));
    sortChildren(m_root.get());
    QModelIndexList moved;
    moved.reserve(nodes.size());
    for (const Node *node : std::as_const(nodes))
        moved.append(indexFor(node));
    changePersistentIndexList(previous, moved);
    emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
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
    // git lists paths sorted already; checking is far cheaper than sorting tens of thousands again.
    const auto byPath = [](const FileChange &a, const FileChange &b) { return a.path < b.path; };
    if (!std::is_sorted(files.cbegin(), files.cend(), byPath))
        std::stable_sort(files.begin(), files.end(), byPath);

    // Forget choices for files that are no longer in the list.
    QSet<QString> present;
    for (const FileChange &file : std::as_const(files))
        present.insert(file.path);
    const int checkedBefore = checkedCount();
    m_unchecked.intersect(present);
    for (auto it = m_untickOnArrival.begin(); it != m_untickOnArrival.end();) {
        if (present.contains(*it)) {
            m_unchecked.insert(*it);
            it = m_untickOnArrival.erase(it);
        } else {
            ++it;
        }
    }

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
    if (samePaths) {
        // Same rows, different details: update in place so expansion and selection stay put.
        m_files = std::move(files);
        updateCounts(m_root.get());
        emitChangedRecursively(m_root.get());
    } else {
        // The old rows stay readable until the reset starts: views read them as it is announced.
        beginResetModel();
        m_files = std::move(files);
        rebuild();
        endResetModel();
    }
    emit checkedCountChanged();
}

void FileTreeModel::setLeftOut(QList<FileChange> entries, QSet<QString> folders)
{
    std::sort(entries.begin(), entries.end(), [](const FileChange &a, const FileChange &b) { return a.path < b.path; });
    if (entries == m_leftOut && folders == m_leftOutFolders)
        return;
    beginResetModel();
    m_leftOut = std::move(entries);
    m_leftOutFolders = std::move(folders);
    rebuild();
    endResetModel();
}

void FileTreeModel::rebuild()
{
    m_root = std::make_unique<Node>();

    if (m_grouping != Grouping::Folders) {
        rebuildWithoutFolders();
        return;
    }

    QHash<QString, Node *> folders;
    const auto folderFor = [&](const QString &folderPath, const auto &self) -> Node * {
        if (folderPath.isEmpty())
            return m_root.get();
        if (Node *known = folders.value(folderPath))
            return known;
        const qsizetype slash = folderPath.lastIndexOf(QLatin1Char('/'));
        Node *parent = self(slash < 0 ? QString() : folderPath.left(slash), self);
        auto child = std::make_unique<Node>();
        child->name = folderPath.mid(slash + 1);
        child->path = folderPath;
        child->parent = parent;
        Node *made = child.get();
        parent->children.push_back(std::move(child));
        folders.insert(folderPath, made);
        return made;
    };
    for (int i = 0; i < m_files.size(); ++i) {
        const FileChange &file = m_files.at(i);
        if (!passesFilter(file))
            continue;
        const qsizetype slash = file.path.lastIndexOf(QLatin1Char('/'));
        Node *folder = folderFor(slash < 0 ? QString() : file.path.left(slash), folderFor);
        auto leaf = std::make_unique<Node>();
        leaf->name = file.path.mid(slash + 1);
        leaf->path = file.path;
        leaf->fileIndex = i;
        leaf->parent = folder;
        folder->children.push_back(std::move(leaf));
    }
    for (int i = 0; i < m_leftOut.size(); ++i) {
        const FileChange &entry = m_leftOut.at(i);
        if (!passesFilter(entry))
            continue;
        const qsizetype slash = entry.path.lastIndexOf(QLatin1Char('/'));
        Node *folder = folderFor(slash < 0 ? QString() : entry.path.left(slash), folderFor);
        auto leaf = std::make_unique<Node>();
        leaf->name = entry.path.mid(slash + 1);
        leaf->path = entry.path;
        leaf->leftOutIndex = i;
        leaf->parent = folder;
        folder->children.push_back(std::move(leaf));
    }

    foldFmodProjects(folders);

    // Collapse chains of single folders; the order comes from the sort afterwards. An FMOD project's
    // row keeps its own place, and what it holds stays as it is.
    const auto tidy = [](Node *node, const auto &self) -> void {
        if (node->fmod)
            return;
        for (auto &child : node->children) {
            while (child->isFolder() && !child->fmod && child->children.size() == 1 && child->children.front()->isFolder()
                   && !child->children.front()->fmod) {
                std::unique_ptr<Node> only = std::move(child->children.front());
                child->name += QLatin1Char('/') + only->name;
                child->path = only->path;
                child->children = std::move(only->children);
                for (auto &grandchild : child->children)
                    grandchild->parent = child.get();
            }
            self(child.get(), self);
        }
    };
    tidy(m_root.get(), tidy);
    nestMetaFiles(m_root.get());
    sortChildren(m_root.get());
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
    const auto addLeftOut = [this](Node *parent) {
        for (int i = 0; i < m_leftOut.size(); ++i) {
            if (!passesFilter(m_leftOut.at(i)))
                continue;
            auto leaf = std::make_unique<Node>();
            leaf->name = m_leftOut.at(i).path;
            leaf->path = m_leftOut.at(i).path;
            leaf->leftOutIndex = i;
            leaf->parent = parent;
            leaf->row = int(parent->children.size());
            parent->children.push_back(std::move(leaf));
        }
    };

    if (m_grouping == Grouping::Flat) {
        for (int i = 0; i < m_files.size(); ++i) {
            if (passesFilter(m_files.at(i)))
                addLeaf(m_root.get(), i);
        }
        addLeftOut(m_root.get());
        gatherFmodRows(m_root.get());
        nestMetaFiles(m_root.get());
        sortChildren(m_root.get());
        updateCounts(m_root.get());
        return;
    }

    if (m_grouping != Grouping::ByChange) {
        std::map<std::pair<int, QString>, std::unique_ptr<Node>> groups;
        const QDateTime now = QDateTime::currentDateTime();
        for (int i = 0; i < m_files.size(); ++i) {
            if (!passesFilter(m_files.at(i)))
                continue;
            const GroupKey key = groupOf(m_files.at(i).path, now);
            std::unique_ptr<Node> &group = groups[{key.order, key.label}];
            if (!group) {
                group = std::make_unique<Node>();
                group->name = key.label;
                group->groupIcon = key.icon;
            }
            addLeaf(group.get(), i);
        }
        for (auto &[key, group] : groups) {
            group->parent = m_root.get();
            group->row = int(m_root->children.size());
            m_root->children.push_back(std::move(group));
        }
    }
    // Headings in the order a person reads them, and only the ones that have something in them.
    const ChangeKind order[] = {ChangeKind::Conflicted, ChangeKind::New, ChangeKind::Modified,
                                ChangeKind::Renamed, ChangeKind::Deleted};
    for (ChangeKind kind : order) {
        if (m_grouping != Grouping::ByChange)
            break;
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
    // What is left out comes last, under a heading of its own.
    auto heading = std::make_unique<Node>();
    heading->groupKind = int(ChangeKind::LeftOut);
    heading->parent = m_root.get();
    heading->row = int(m_root->children.size());
    addLeftOut(heading.get());
    if (!heading->children.empty())
        m_root->children.push_back(std::move(heading));
    gatherFmodRows(m_root.get());
    nestMetaFiles(m_root.get());
    sortChildren(m_root.get());
    updateCounts(m_root.get());
}

FileTreeModel::GroupKey FileTreeModel::groupOf(const QString &path, const QDateTime &now) const
{
    if (m_grouping == Grouping::ByDate) {
        const QDateTime when = m_modified.value(path);
        if (!when.isValid())
            return {5, L(QStringLiteral("files.group.whenUnknown")), QStringLiteral("history")};
        const qint64 days = when.date().daysTo(now.date());
        if (days <= 0)
            return {0, L(QStringLiteral("files.group.today")), QStringLiteral("history")};
        if (days == 1)
            return {1, L(QStringLiteral("files.group.yesterday")), QStringLiteral("history")};
        if (days < 7)
            return {2, L(QStringLiteral("files.group.thisWeek")), QStringLiteral("history")};
        if (days < 31)
            return {3, L(QStringLiteral("files.group.thisMonth")), QStringLiteral("history")};
        return {4, L(QStringLiteral("files.group.earlier")), QStringLiteral("history")};
    }
    if (m_grouping == Grouping::BySize) {
        const qint64 bytes = m_sizes.value(path, -1);
        if (bytes < 0)
            return {3, L(QStringLiteral("files.group.sizeUnknown")), QStringLiteral("file")};
        if (bytes >= kBigFileBytes)
            return {0, L(QStringLiteral("files.group.big")), QStringLiteral("big-file")};
        if (bytes >= kMediumFileBytes)
            return {1, L(QStringLiteral("files.group.medium")), QStringLiteral("file")};
        return {2, L(QStringLiteral("files.group.small")), QStringLiteral("file")};
    }
    const auto owner = m_lockOwners.constFind(path);
    if (owner == m_lockOwners.constEnd())
        return {2, L(QStringLiteral("files.group.notReserved")), QStringLiteral("unlock")};
    if (m_myLocks.contains(path))
        return {0, L(QStringLiteral("files.group.reservedByYou")), QStringLiteral("lock")};
    return {1, L(QStringLiteral("files.group.reservedBy"), {{QStringLiteral("person"), *owner}}), QStringLiteral("lock")};
}

void FileTreeModel::updateCounts(Node *node)
{
    if (!node->isFolder()) {
        node->fileCount = 1;
        node->tickableCount = !node->isLeftOut() && isTickable(node->path) ? 1 : 0;
        node->leftOutCount = node->isLeftOut() ? 1 : 0;
        node->checkedCount = node->tickableCount > 0 && !m_unchecked.contains(node->path) ? 1 : 0;
        for (auto &child : node->children) { // a file's own .meta, nested under it
            updateCounts(child.get());
            node->fileCount += child->fileCount;
            node->checkedCount += child->checkedCount;
            node->tickableCount += child->tickableCount;
            node->leftOutCount += child->leftOutCount;
        }
        return;
    }
    node->fileCount = 0;
    node->checkedCount = 0;
    node->tickableCount = 0;
    node->leftOutCount = 0;
    for (auto &child : node->children) {
        updateCounts(child.get());
        node->fileCount += child->fileCount;
        node->checkedCount += child->checkedCount;
        node->tickableCount += child->tickableCount;
        node->leftOutCount += child->leftOutCount;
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
    if (!node || node->isFolder())
        return nullptr;
    return node->isLeftOut() ? &m_leftOut.at(node->leftOutIndex) : &m_files.at(node->fileIndex);
}

QModelIndex FileTreeModel::indexForPath(const QString &filePath) const
{
    // Walked rather than jumped into: a heading row has no path of its own, and a flat list has no
    // folders to walk down, so every shape is searched the same way.
    const auto find = [&](const Node *node, const auto &self) -> const Node * {
        for (const auto &child : node->children) {
            if (!child->isFolder() && child->path == filePath)
                return child.get();
            if (!child->children.empty()) {
                if (const Node *found = self(child.get(), self))
                    return child->fmod ? child.get() : found; // a file inside an FMOD row is the row
            }
        }
        return nullptr;
    };
    return indexFor(find(m_root.get(), find));
}

void FileTreeModel::collectFiles(const Node *node, QList<int> &fileIndexes) const
{
    if (!node->isFolder()) {
        if (!node->isLeftOut()) // a left-out row is never ticked, saved or discarded with its folder
            fileIndexes.append(node->fileIndex);
        for (const auto &child : node->children) // its .meta goes wherever the file goes
            collectFiles(child.get(), fileIndexes);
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

void FileTreeModel::untickWhenListed(const QString &path)
{
    m_untickOnArrival.insert(path);
}

void FileTreeModel::emitChangedRecursively(const Node *node)
{
    if (node->children.empty() || node->fmod)
        return;
    const QModelIndex parentIndex = indexFor(node);
    emit dataChanged(index(0, 0, parentIndex), index(int(node->children.size()) - 1, 0, parentIndex));
    for (const auto &child : node->children)
        emitChangedRecursively(child.get());
}

QModelIndex FileTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    const Node *node = nodeFor(parent);
    if (column != 0 || row < 0 || row >= int(node->children.size()) || node->fmod)
        return {};
    return createIndex(row, 0, node->children[row].get());
}

QModelIndex FileTreeModel::parent(const QModelIndex &child) const
{
    return child.isValid() ? indexFor(nodeFor(child)->parent) : QModelIndex();
}

int FileTreeModel::rowCount(const QModelIndex &parent) const
{
    const Node *node = nodeFor(parent);
    return parent.column() > 0 || node->fmod ? 0 : int(node->children.size());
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
    const FileChange *file = fileAt(index);

    switch (role) {
    case Qt::AccessibleTextRole:
        if (node->fmod)
            return L(QStringLiteral("files.fmodProject"));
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
        if (const int notes = m_noteCounts.value(file->path); notes > 0)
            parts << Ln(QStringLiteral("files.a11y.notes"), notes, {{QStringLiteral("count"), notes}});
        if (const auto other = m_otherVersions.constFind(file->path); other != m_otherVersions.constEnd())
            parts << OtherVersionChanges::describe(other->constFirst(), QDateTime::currentDateTime());
        if (m_checkable)
            parts << L(m_unchecked.contains(file->path) ? QStringLiteral("files.a11y.notTicked") : QStringLiteral("files.a11y.ticked"));
        return parts.join(QStringLiteral(", "));
    }
    case Qt::DisplayRole:
        if (node->fmod)
            return L(QStringLiteral("files.fmodProject"));
        if (node->groupKind >= 0)
            return groupName(ChangeKind(node->groupKind));
        if (!node->groupIcon.isEmpty())
            return node->name;
        return PathUtils::displayPath(node->name);
    case GroupIconRole:
        return node->fmod ? QStringLiteral("file-audio") : node->groupIcon;
    case FmodProjectRole:
        return node->fmod;
    case ModifiedRole:
        return file ? m_modified.value(file->path) : QDateTime();
    case Qt::ToolTipRole:
        if (file && file->kind == ChangeKind::Renamed)
            return L(QStringLiteral("changes.renamedFrom"), {{QStringLiteral("file"), PathUtils::displayPath(file->path)}, {QStringLiteral("original"), PathUtils::displayPath(file->originalPath)}});
        return PathUtils::displayPath(node->path);
    case Qt::CheckStateRole:
        // Nothing to tick in a left-out row, or in a folder or heading holding only those.
        if (!m_checkable || node->isLeftOut() || (node->leftOutCount > 0 && node->leftOutCount == node->fileCount))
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
    case NoteCountRole:
        return file ? m_noteCounts.value(file->path) : 0;
    case OtherVersionRole: {
        const auto other = file ? m_otherVersions.constFind(file->path) : m_otherVersions.constEnd();
        return other != m_otherVersions.constEnd() ? other->constFirst().version : QString();
    }
    case OtherVersionColorRole: {
        const auto other = file ? m_otherVersions.constFind(file->path) : m_otherVersions.constEnd();
        return other != m_otherVersions.constEnd() ? other->constFirst().colorIndex : 0;
    }
    case OtherVersionTipRole: {
        const auto other = file ? m_otherVersions.constFind(file->path) : m_otherVersions.constEnd();
        if (other == m_otherVersions.constEnd())
            return QString();
        const QDateTime now = QDateTime::currentDateTime();
        QStringList lines;
        for (const OtherVersionChange &change : *other)
            lines.append(OtherVersionChanges::describe(change, now));
        return lines.join(QLatin1Char('\n'));
    }
    case ReservableRole:
        return file && !node->isLeftOut() && isReservable(file->path);
    case LeftOutFolderRole:
        return node->isLeftOut() && m_leftOutFolders.contains(node->path);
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
