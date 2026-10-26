#pragma once

#include "core/coordination/OtherVersionChanges.h"
#include "core/model/FileChange.h"

#include <QDateTime>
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
        StoredSeparatelyRole,        // files: kept alongside the project rather than in its history
        TickableRole,                ///< false for a file somebody else reserved, and a folder of only those
        SizeRole,                    ///< files: bytes on disk as qint64, invalid when not known
        NoteCountRole,               ///< files: how many notes are about the file, 0 for none
        ReservableRole,              ///< files: the lock column offers to reserve it or give it back
        LeftOutFolderRole,           ///< a left-out row standing for a whole folder .gitignore leaves out
        ModifiedRole,                ///< files: when the file on disk last changed (QDateTime), invalid when not known
        GroupIconRole,               ///< a heading of a grouped list: its icon name; empty for anything else
        FmodProjectRole,             ///< an FMOD Studio project's Metadata folder, shown as one row (docs/16)
        OtherVersionRole,            ///< files: the other version that changed it lately, newest (docs/17 TA-5); empty for none
        OtherVersionColorRole,       ///< files: that version's colour index
        OtherVersionTipRole,         ///< files: every other version's change, one line each
    };

    // How the rows are arranged. Folders is the default; the other two are what the toggle above
    // the list offers (docs/07).
    enum class Grouping {
        Folders,  // a folder tree, one row per folder
        Flat,       // one row per file, showing its whole path
        ByChange,   // grouped under New / Edited / Deleted / Renamed
        ByDate,     ///< grouped by when the file last changed: today, yesterday, this week, this month, earlier
        BySize,     ///< grouped into big, medium and small files
        ByReserved, ///< grouped by who reserved the file: you first, then others by name, then nobody
    };

    /// What files are ordered by inside their folder or group. Folders always come before files.
    enum class SortKey {
        Name,     ///< by name (in the flat list, by the whole path)
        Size,     ///< by bytes on disk; files with no known size sort as the smallest
        Reserved, ///< not reserved, then reserved by the user, then by someone else (by name)
        Modified, ///< by when the file last changed on disk; unknown times sort as the oldest
        Location, ///< by the folder the file is in, then by name
    };

    explicit FileTreeModel(bool checkable, QObject *parent = nullptr);
    ~FileTreeModel() override;

    void setFiles(QList<FileChange> files);
    // Who has reserved which file (path -> owner name), and which of those are the user's own.
    void setLocks(QHash<QString, QString> ownerByPath, QSet<QString> mine);
    const QList<FileChange> &files() const { return m_files; }
    /// Files and folders .gitignore leaves out, listed after the changes as rows that can't be
    /// ticked, saved or discarded (kind LeftOut); `folders` are the paths that stand for a whole folder.
    /// Empty hides them again.
    void setLeftOut(QList<FileChange> entries, QSet<QString> folders);
    const QList<FileChange> &leftOut() const { return m_leftOut; }
    bool isCheckable() const { return m_checkable; }
    /// Turns the ticks on or off; either way every file starts ticked again.
    void setCheckable(bool checkable);

    // Shows only the files whose path contains `text`, ignoring case. An empty text shows them all.
    // Filtering changes what is on screen and nothing else: a ticked file stays ticked while hidden.
    void setFilter(const QString &text);
    QString filter() const { return m_filter; }

    // Which files are stored alongside the project (Git LFS), so the list can say so.
    void setStoredSeparately(QSet<QString> paths);

    /// Files listed without a change mark, by path: the File tree shows every file of the project and
    /// marks only the ones that differ.
    void setUnmarked(QSet<QString> paths);

    /// How many notes are about each file, by path (docs/06). Files left out have none.
    void setNoteCounts(QHash<QString, int> countsByPath);

    /// The files changed lately in other versions (docs/17 TA-5), newest first per file.
    void setOtherVersionChanges(const QList<OtherVersionChange> &changes);

    /// How big each file is on disk, by path. Files left out show no size.
    void setSizes(QHash<QString, qint64> bytesByPath);
    bool hasSizes() const { return !m_sizes.isEmpty(); }
    /// When each file last changed on disk, by path, for the Modified column and grouping by date.
    void setModifiedTimes(QHash<QString, QDateTime> timesByPath);
    bool hasModifiedTimes() const { return !m_modified.isEmpty(); }
    /// Whether any file in the list is reserved, so a view can give reservations their own column.
    bool hasLocks() const { return !m_lockOwners.isEmpty(); }
    /// Turns on the lock column: every file can be reserved or given back from its row and its
    /// right-click menu. Only a project with an online copy offers it.
    void setReservingOffered(bool offered);
    bool reservingOffered() const { return m_reservingOffered; }
    /// Whether `path` can be reserved or given back from its row (ReservableRole).
    bool isReservable(const QString &path) const;
    /// False for a file somebody else reserved: it cannot be ticked, so it is never saved by accident.
    /// The save itself still refuses it (lockedByOthers); this only says so before Save is pressed.
    bool isTickable(const QString &path) const;

    /// Orders the rows without rebuilding them, so expansion and selection stay where they are.
    void setSort(SortKey key, Qt::SortOrder order);
    SortKey sortKey() const { return m_sortKey; }
    Qt::SortOrder sortOrder() const { return m_sortOrder; }

    void setGrouping(Grouping grouping);
    Grouping grouping() const { return m_grouping; }

    // How many files are on screen with the current filter, and how many exist in all.
    int visibleFileCount() const;

    const FileChange *fileAt(const QModelIndex &index) const; // nullptr for folders
    QModelIndex indexForPath(const QString &filePath) const;
    QList<FileChange> filesUnder(const QModelIndex &index) const; // the file itself, or all inside a folder

    QList<FileChange> checkedFiles() const;
    int checkedCount() const;
    /// How many files could be ticked: every file but those somebody else reserved.
    int tickableCount() const;
    void setAllChecked(bool checked);
    /// Leaves `path` unticked when it next appears in the list, e.g. a copy GitEase just wrote that
    /// the person has not chosen to save yet. Forgotten once the file has been listed.
    void untickWhenListed(const QString &path);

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
    /// A heading of the ByDate, BySize and ByReserved groupings: where it goes, its words, its icon.
    struct GroupKey {
        int order = 0;
        QString label;
        QString icon;
    };
    /// The heading `path` goes under in the current grouping (one of the three above).
    GroupKey groupOf(const QString &path, const QDateTime &now) const;
    // The Flat and ByChange shapes, which have no folders in them.
    void rebuildWithoutFolders();
    // Whether the search box lets this file through.
    bool passesFilter(const FileChange &file) const;
    void updateCounts(Node *node);
    /// Turns the Metadata folder of each FMOD Studio project among the files into one row holding
    /// its object files and the project's .fspro, so they tick, save and show as one (docs/16).
    void foldFmodProjects(QHash<QString, Node *> &folders);
    /// The same for the shapes without folders: the files of each FMOD project under `node` (and the
    /// headings below it) become one row in the place of the first of them.
    void gatherFmodRows(Node *node);
    /// Puts every "X.meta" under the row of "X" when both sit side by side (a Unity project gives
    /// every asset one), in `node` and below, so an asset and its .meta read and tick as one.
    void nestMetaFiles(Node *node);
    /// Orders `node`'s children (and theirs) by the current sort and renumbers their rows.
    void sortChildren(Node *node);
    /// Whether `a` goes before `b` under the current sort.
    bool before(const Node &a, const Node &b) const;
    /// Re-sorts in place as a layout change, moving persistent indexes with their rows.
    void resort();
    Node *nodeFor(const QModelIndex &index) const;
    QModelIndex indexFor(const Node *node) const;
    void collectFiles(const Node *node, QList<int> &fileIndexes) const;
    void emitChangedRecursively(const Node *node);

    bool m_checkable;
    Grouping m_grouping = Grouping::Folders;
    SortKey m_sortKey = SortKey::Name;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    QString m_filter;
    QList<FileChange> m_leftOut;     ///< setLeftOut: rows for what .gitignore leaves out
    QSet<QString> m_leftOutFolders;  ///< which of those stand for a whole folder
    QList<FileChange> m_files;
    QSet<QString> m_unchecked; // by path, so choices survive refreshes
    QSet<QString> m_untickOnArrival; ///< paths to leave unticked when they first appear
    QSet<QString> m_storedSeparately;
    QHash<QString, QString> m_lockOwners;
    QSet<QString> m_myLocks;
    QHash<QString, qint64> m_sizes;
    QHash<QString, QDateTime> m_modified;
    QHash<QString, int> m_noteCounts;
    QHash<QString, QList<OtherVersionChange>> m_otherVersions; ///< by path, newest first
    QSet<QString> m_unmarked;
    bool m_reservingOffered = false;
    std::unique_ptr<Node> m_root;
};

} // namespace gitease::core
