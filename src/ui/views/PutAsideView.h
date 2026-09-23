#pragma once

#include "core/model/PutAsideEntry.h"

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

namespace gitease::ui {

class DiffView;

// "Put aside" tab: everything GitEase kept safe (unsaved work put aside and safety backups),
// with a look inside and one-click "Bring back".
class PutAsideView final : public QWidget {
    Q_OBJECT
public:
    PutAsideView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent = nullptr);

    // Advanced mode with the destructive switch on is what makes "Forget" available at all
    // (docs/01): throwing kept work away is the one thing here that cannot be undone.
    void setAdvancedMode(bool advanced);

    // Selects an entry (e.g. when a red row on the timeline is opened).
    void selectEntry(const QString &ref);

    static void confirmAndForget(QWidget *parent, core::IGitBackend &backend, const core::PutAsideEntry &entry);

private:
    void rebuildList();
    void showEntry(int row);
    void showFilePreview(const QModelIndex &index);

    app::AppSettings &m_settings;
    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    core::FileTreeModel *m_files;
    QList<core::PutAsideEntry> m_entries;

    QStackedWidget *m_stack;
    QListWidget *m_list;
    QLabel *m_emptyState;
    QLabel *m_title;
    QLabel *m_details;
    QPushButton *m_bringBack;
    QPushButton *m_forget;
    QTreeView *m_fileTree;
    DiffView *m_preview;

    core::PutAsideEntry m_current;
    int m_request = 0;
};

} // namespace gitease::ui
