#pragma once

#include "core/model/FileChange.h"
#include "core/model/ProjectFiles.h"

#include <QDateTime>
#include <QHash>
#include <QWidget>

class QAbstractItemView;
class QCheckBox;
class QLabel;
class QStackedWidget;
class QTreeView;
template <typename T> class QFutureWatcher;

namespace gitease::core {
class FileTreeModel;
class IGitBackend;
class RepositoryState;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class FileListControls;

class Switch;

class DiffView;
class EmptyState;
class FileTreeDelegate;
class SearchField;
class SegmentedToggle;
class Skeleton;

/// The File tree section: every file of the project, on this computer or in the online copy of
/// the version being worked on, with a preview of the chosen one. "Show differences" marks what
/// differs between the two copies and previews those as changes.
class ProjectFilesView final : public QWidget {
    Q_OBJECT
public:
    /// What the project folder says about its files: sizes, and when each last changed.
    struct DiskFacts {
        QHash<QString, qint64> sizes;
        QHash<QString, QDateTime> changed;
    };

    ProjectFilesView(core::IGitBackend &backend, const platform::IPlatform &platform, app::AppSettings &settings, QWidget *parent = nullptr);
    ~ProjectFilesView() override;

    /// Loads only while on screen, and again when the project changed while it was not.
    void setActive(bool active);
    /// Opens the folders down to `path` and chooses it, now or as soon as the list is in.
    void reveal(const QString &path);

private:
    /// Reads the chosen side's files, and the differences when they are shown.
    void reload();
    /// Rebuilds the list from what was read: every file of the side, marks on the ones that differ.
    void rebuildList();
    /// Reads the project folder's file sizes on a worker thread; the list shows them when they arrive.
    void readSizes();
    void showPreview(const QModelIndex &index);
    void updateSummary();
    /// Feeds the list who reserved what and which files can be reserved from their row, and turns the
    /// lock column on for a project with an online copy.
    void updateReserving();
    /// Reads which kinds of file the project stores alongside itself, once per snapshot.
    void loadLargeFileSetup();
    /// Reserves `path`, or gives it back when it is the person's own reservation.
    void reserveOrGiveBack(const QString &path);
    /// Right-click on a row: the same actions the viewer's buttons and the lock offer for that file.
    void showContextMenu(const QPoint &position);
    /// The right-click menu for whatever is under `position` in `view` (the rows or the grid).
    void showContextMenuIn(QAbstractItemView *view, const QPoint &position);
    /// What the list was loaded for; a different answer means it is out of date.
    QString stateKey() const;

    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    core::RepositoryState &m_state;
    core::FileTreeModel *m_model;
    QWidget *m_table = nullptr; ///< the tree under its sortable column names
    QWidget *m_listPage = nullptr; ///< the rows or the grid, as one page of the stack
    FileTreeDelegate *m_delegate;
    SegmentedToggle *m_side;

    QString m_wantedPath; ///< reveal()'s file, chosen once the list has it
    Skeleton *m_skeleton = nullptr; ///< file rows while the project's files load
    /// Chooses m_wantedPath when the list has it; true when it did.
    bool takeWantedPath(); ///< Folders, List or What happened, as in the other file lists
    Switch *m_differences;
    SearchField *m_search;
    QLabel *m_summary;
    QStackedWidget *m_stack;
    QTreeView *m_tree;
    EmptyState *m_empty;
    DiffView *m_preview;
    QFutureWatcher<DiskFacts> *m_sizeWatcher;
    QHash<QString, QDateTime> m_diskTimes; ///< when each file in the project folder last changed, once read
    FileListControls *m_arrange = nullptr; ///< Group by, List / Grid and the grid

    core::ProjectFiles m_files;
    QList<core::FileChange> m_differing;  ///< this computer against the online copy
    QHash<QString, qint64> m_diskSizes;   ///< the project folder's sizes, once read
    bool m_active = false;
    bool m_loading = false;
    bool m_reloadAgain = false;
    QString m_loadedFor;
    QStringList m_trackedPatterns; ///< the kinds of file stored alongside the project
    QString m_setupHead;           ///< the snapshot m_trackedPatterns were read at
    int m_request = 0;
};

} // namespace gitease::ui
