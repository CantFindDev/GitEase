#pragma once

#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QListWidget;
class QTreeView;

namespace gitease::core {
class FileTreeModel;
class IGitBackend;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class DiffView;
class PillButton;

/// Incoming mode (docs/ui/05 §4): one person's snapshots that are online and not on this computer
/// yet, what they change together, and the one way to get them: the same Sync as the rail.
class IncomingView final : public QWidget {
    Q_OBJECT
public:
    IncomingView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent = nullptr);

    /// Shows a run of online snapshots by one person, newest first.
    void showRun(const QList<core::Snapshot> &snapshots);
    /// Mirrors the rail's Sync button, so this screen offers exactly the same action.
    void setSync(const QString &text, const QString &iconName, bool enabled, const QString &toolTip);

signals:
    void syncRequested();
    /// One of the listed snapshots was opened, to be shown on its own.
    void snapshotChosen(const gitease::core::Snapshot &snapshot);

private:
    /// Reads each snapshot's files, oldest first, and merges them into what the run changes as a whole.
    void loadFiles(int index);
    void showPreview(const QModelIndex &index);

    core::IGitBackend &m_backend;
    QList<core::Snapshot> m_snapshots;          ///< newest first
    QHash<QString, core::FileChange> m_combined;
    QList<QString> m_order;
    core::FileTreeModel *m_files;
    QLabel *m_title;
    QLabel *m_meta;
    QLabel *m_hint;
    PillButton *m_sync;
    QListWidget *m_list;
    QLabel *m_filesLabel;
    QTreeView *m_tree;
    DiffView *m_preview;
    int m_request = 0;         ///< which run the file lists being read belong to
    int m_previewRequest = 0;  ///< which file the preview being read is for
};

} // namespace gitease::ui
