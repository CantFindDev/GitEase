#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/PutAsideEntry.h"

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}
namespace gitease::platform {
class IPlatform;
}

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class BigTabBar;
class ChangesView;
class GitHubSession;
class HelpView;
class NoticeBar;
class PutAsideView;
class TimelineView;

// The open project: its name, the version picker ("You're working on [main ▾]"), notices (visiting,
// decisions, undo) and the big tabs: Changed files / History of this version / All versions / Put aside.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, GitHubSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);

private:
    enum Tab { ChangesTab, HistoryTab, AllVersionsTab, PutAsideTab, HelpTab };

    void onOpened();
    void onStatusChanged();
    void showTab(int index);
    void updateTabs();
    void updateNotices();
    void loadVersionList();
    void rebuildVersionPicker();
    void onVersionPicked(int index);
    void updateVersionHint();
    void rebuildBringInMenu();
    void rebuildMoreMenu();
    void showUndo(const QString &message, std::function<void()> undo);
    void updateSyncButton();
    void onSyncClicked();
    void startSync();
    bool offerBigFileStorage(const core::UserFacingError &error);
    void checkOnline();

    void switchVersion(const QString &name);
    void startNewVersion();
    void renameCurrentVersion();
    void bringIn(const QString &name);

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    GitHubSession &m_session;
    QPushButton *m_sync;
    QTimer *m_checkTimer;
    QString m_lastCheckProblem;
    QLabel *m_projectName;
    QLabel *m_projectPath;
    QComboBox *m_versionPicker;
    QPushButton *m_newVersion;
    QPushButton *m_bringIn;
    QMenu *m_bringInMenu;
    QPushButton *m_more;
    QMenu *m_moreMenu;
    QLabel *m_versionHint;
    NoticeBar *m_visitNotice;
    NoticeBar *m_decisionNotice;
    NoticeBar *m_undoNotice;
    bool m_undoRunning = false;
    BigTabBar *m_tabBar;
    QStackedWidget *m_pages;
    ChangesView *m_changes;
    TimelineView *m_history;
    TimelineView *m_allVersions;
    PutAsideView *m_putAside;
    HelpView *m_help;

    QList<core::VersionInfo> m_versions;
    QString m_versionsLoadedFor; // version + snapshot the list was loaded for
    bool m_loadingVersions = false;
    bool m_wasDeciding = false;
};

} // namespace gitease::ui
