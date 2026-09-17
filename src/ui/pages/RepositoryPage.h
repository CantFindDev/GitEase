#pragma once

#include "core/model/PutAsideEntry.h"

#include <QWidget>

#include <functional>

class QLabel;
class QMenu;
class QTabWidget;
class QTimer;
class QToolButton;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}
namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class ChangesView;
class NoticeBar;
class PutAsideView;
class TimelineView;

// The open project: name, the versions menu, notices (visiting, decisions, undo) and the
// Changes / Timeline / Put aside tabs.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

private:
    void onOpened();
    void onStatusChanged();
    void updateTabTitles();
    void updateNotices();
    void rebuildVersionMenu();
    void showUndo(const QString &message, std::function<void()> undo);

    void switchVersion(const QString &name);
    void startNewVersion();
    void renameCurrentVersion();

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    QLabel *m_projectName;
    QLabel *m_projectPath;
    QToolButton *m_versionButton;
    QMenu *m_versionMenu;
    NoticeBar *m_visitNotice;
    NoticeBar *m_decisionNotice;
    NoticeBar *m_undoNotice;
    QTimer *m_undoTimer;
    QTabWidget *m_tabs;
    ChangesView *m_changes;
    TimelineView *m_timeline;
    PutAsideView *m_putAside;
    bool m_wasDeciding = false;
};

} // namespace gitease::ui
