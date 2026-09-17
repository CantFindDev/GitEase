#pragma once

#include "core/model/FileChange.h"

#include <QSet>
#include <QWidget>

class QCheckBox;
class QLabel;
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
class SnapshotComposer;

// "Changes" tab: changed files as a folder tree with checkboxes, a preview, and saving a snapshot.
class ChangesView final : public QWidget {
    Q_OBJECT
public:
    ChangesView(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

private:
    void onOpened();
    void onStatusChanged();
    void updateWarnings();
    void updateCounts();
    void onListRebuilt();
    void onCurrentChanged(const QModelIndex &current);
    void loadPreview(bool pathChanged);

    void save(const QString &message);
    void askForIdentityThenSave(const QString &message);
    void confirmAndDiscard(const QList<core::FileChange> &files);
    void includeCaseRenames();
    void showContextMenu(const QPoint &position);

    QList<core::FileChange> selectedFiles() const;
    void setActionRunning(bool running);

    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    core::RepositoryState &m_state;
    core::FileTreeModel &m_model;

    QLabel *m_collisionWarning;
    QWidget *m_renameBanner;
    QLabel *m_renameText;
    QCheckBox *m_selectAll;
    QTreeView *m_files;
    QLabel *m_emptyState;
    SnapshotComposer *m_composer;
    DiffView *m_preview;

    QString m_currentPath;           // selected file; survives list refreshes
    QSet<QString> m_collapsedFolders; // folders the user closed; everything else starts open
    int m_previewRequest = 0;
    int m_runningActions = 0;        // save/discard/rename in flight
};

} // namespace gitease::ui
