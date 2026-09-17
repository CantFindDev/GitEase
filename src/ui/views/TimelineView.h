#pragma once

#include "core/model/FileChange.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/Snapshot.h"

#include <QWidget>

class QLabel;
class QListView;
class QRadioButton;
class QStackedWidget;
class QTreeView;

namespace gitease::core {
class FileTreeModel;
class IGitBackend;
class RepositoryState;
}
namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class DiffView;
class TimelineModel;

// "Timeline" tab: snapshots in version lanes; selecting one shows its files and previews,
// and any file can be restored to how it was in that snapshot.
class TimelineView final : public QWidget {
    Q_OBJECT
public:
    TimelineView(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

    // Loads lazily: only while the tab is visible, and again when something changed.
    void setActive(bool active);

private:
    void onOpened();
    void onStatusChanged();
    void reloadIfNeeded();
    void reload();
    void showSnapshot(const QModelIndex &index);
    void showFilePreview(const QModelIndex &index);
    void showFileContextMenu(const QPoint &position);
    void showTimelineMenu(const QPoint &position);
    void confirmAndRestore(const core::FileChange &file);

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    TimelineModel *m_model;
    core::FileTreeModel *m_files;

    QRadioButton *m_allVersions;
    QRadioButton *m_thisVersion;
    QStackedWidget *m_stack;
    QListView *m_list;
    QLabel *m_emptyState;
    QLabel *m_snapshotTitle;
    QLabel *m_snapshotDetails;
    QTreeView *m_fileTree;
    DiffView *m_preview;

    bool m_active = false;
    bool m_needsReload = true;
    bool m_loading = false;
    QString m_lastHead;
    core::Snapshot m_snapshot;   // the selected snapshot
    core::PutAsideEntry m_kept;  // the selected kept work, when a red row is selected
    bool m_showingKept = false;
    QString m_selectedFilePath;  // survives switching between snapshots
    int m_request = 0;
};

} // namespace gitease::ui
