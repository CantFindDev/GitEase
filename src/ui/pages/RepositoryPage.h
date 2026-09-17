#pragma once

#include "core/model/FileChange.h"

#include <QWidget>

class QCheckBox;
class QLabel;
class QListView;
class QPushButton;

namespace gitease::core {
class ChangedFilesModel;
class IGitBackend;
class RepositoryState;
}
namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class DiffView;
class SnapshotComposer;

// The open project: changed files with checkboxes, a preview, and saving a snapshot.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

private:
    void onOpened();
    void onStatusChanged();
    void updateWarnings();
    void updateCounts();
    void restoreCurrentFile();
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
    core::ChangedFilesModel &m_model;

    QLabel *m_projectName;
    QLabel *m_projectPath;
    QLabel *m_collisionWarning;
    QWidget *m_renameBanner;
    QLabel *m_renameText;
    QCheckBox *m_selectAll;
    QListView *m_files;
    QLabel *m_emptyState;
    SnapshotComposer *m_composer;
    DiffView *m_preview;

    QString m_currentPath;   // survives list refreshes
    int m_previewRequest = 0;
    int m_runningActions = 0; // save/discard/rename in flight
};

} // namespace gitease::ui
