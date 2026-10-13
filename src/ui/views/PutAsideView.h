#pragma once

#include "core/model/PutAsideEntry.h"
#include "core/safety/BackupRetention.h"
#include "ui/KeptWorkText.h"

#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTreeView;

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

class DiffView;
class EmptyState;
class PaneHeader;
class Skeleton;

// "Put aside" tab: everything GitEase kept safe (unsaved work put aside and safety backups),
// with a look inside and one-click "Bring back".
class PutAsideView final : public QWidget {
    Q_OBJECT
public:
    PutAsideView(core::IGitBackend &backend, const platform::IPlatform &platform, app::AppSettings &settings, QWidget *parent = nullptr);

    // Advanced mode with the destructive switch on is what makes "Forget" available at all
    // (docs/01): throwing kept work away is the one thing here that cannot be undone.
    void setAdvancedMode(bool advanced);

    // Selects an entry (e.g. when a red row on the timeline is opened).
    void selectEntry(const QString &ref);

    /// Where a finished bring-back offers its Undo.
    void setUndoPresenter(UndoPresenter undo) { m_undo = std::move(undo); }

    static void confirmAndForget(QWidget *parent, core::IGitBackend &backend, const core::PutAsideEntry &entry);

private:
    void rebuildList();
    void showEntry(int row);
    void showFilePreview(const QModelIndex &index);
    /// Shows "Bring back selected" only while some, but not all, files are ticked.
    void updateBringBackButtons();
    /// Measures the safety backups again for the readout beside the heading.
    void refreshUsage();
    /// Asks, naming how many backups and how much space, then forgets every safety backup.
    void confirmAndForgetAll();
    /// Right-click on a put-aside card: the same Bring back and Forget… as the buttons under it.
    void showEntryMenu(const QPoint &position);
    /// Right-click on one of its files: bring back that file, or all of them.
    void showFileMenu(const QPoint &position);

    app::AppSettings &m_settings;
    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    core::RepositoryState &m_state;
    core::FileTreeModel *m_files;
    QList<core::PutAsideEntry> m_entries;

    QStackedWidget *m_stack;
    QListWidget *m_list;
    EmptyState *m_emptyState;
    QLabel *m_title;   ///< "Put aside", the screen's heading
    QLabel *m_details; ///< how many entries are kept, beside the heading
    QLabel *m_usage;   ///< how many safety backups there are and the space they hold
    QPushButton *m_forgetAll;
    core::BackupUsage m_backupUsage;
    int m_usageRequest = 0;
    PaneHeader *m_entryHeader = nullptr; ///< the chosen entry's name, and its actions
    QPushButton *m_bringBack;
    QPushButton *m_bringBackSelected;
    QPushButton *m_forget;
    QTreeView *m_fileTree;
    Skeleton *m_filesSkeleton; ///< file rows while an entry's files load
    DiffView *m_preview;

    core::PutAsideEntry m_current;
    UndoPresenter m_undo;
    int m_request = 0;
};

} // namespace gitease::ui
