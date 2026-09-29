#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/PutAsideEntry.h"

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QDockWidget;
class QMainWindow;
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

class PillButton;
class RailNav;
class RailTimeline;
class SearchField;
class VersionPicker;
class SegmentedToggle;
class ChangesView;
class GitHubSession;
class HelpView;
class NoticeBar;
class NotesView;
class ProjectFilesView;
class PutAsideView;
class TimelineView;

// The open project, in the Studio frame (docs/ui/03): a rail on the left with the version picker
// ("You're working on [main ▾]"), Sync and the sections -- Changed files / History of this version /
// All versions / Put aside / Help -- and the workspace on the right with the notices (visiting,
// decisions, undo) over the chosen section's panel.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, GitHubSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);

    // Passes Advanced mode on to the screens that show more in it (docs/01).
    void setAdvancedMode(bool advanced);

    // How the panels are arranged (docs/07). Simple shows one at a time, the way GitEase always
    // has; the other two put several on screen at once.
    enum class Layout { Simple, Review, Advanced };
    void applyLayout(Layout layout);
    Layout layout() const { return m_layout; }
    // Puts the panels back where the preset says, throwing away anything dragged since.
    void resetLayout();
    // Remembers and restores where the person dragged the panels (docs/07).
    void saveLayout() const;
    void restoreLayout();

private:
    enum Tab { ChangesTab, HistoryTab, AllVersionsTab, PutAsideTab, HelpTab, FilesTab, NotesTab };

    void onOpened();
    void onStatusChanged();
    void showTab(int index);
    // Hides the dock title bars in the Simple layout, where the big tabs already name each panel.
    void setDockTitlesVisible(bool visible);
    // Grows the window when a layout needs more room than it has, so panels never overlap.
    void makeRoomForPanels();
    // Divides the room between the panels in the proportions the current arrangement wants.
    void shareOutPanelRoom();

protected:
    // Watches the panel area for the tab strip Qt builds when panels share a place, so the Simple
    // layout can hide it the moment it appears.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateTabs();
    void updateNotices();
    void loadVersionList();
    void rebuildVersionPicker();
    void onVersionPicked(const QString &name);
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

    app::AppSettings &m_settings;
    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    GitHubSession &m_session;
    PillButton *m_sync;
    QTimer *m_checkTimer;
    QString m_lastCheckProblem;
    VersionPicker *m_versionPicker;
    QMenu *m_bringInMenu;
    QMenu *m_moreMenu;
    QLabel *m_versionHint;
    NoticeBar *m_visitNotice;
    NoticeBar *m_decisionNotice;
    NoticeBar *m_undoNotice;
    bool m_undoRunning = false;
    RailNav *m_tabBar; // the rail's sections; the page drives it the way it drove the big tabs
    RailTimeline *m_timeline;       // the rail's list: Changed files, then this version's history
    SegmentedToggle *m_viewToggle;  // Timeline | All versions | File tree, always on screen (docs/ui/04 §2)
    // The panels live in a QMainWindow of their own, which is what makes them dockable: they can be
    // dragged into another place, floated, stacked or hidden (docs/07).
    QMainWindow *m_panelArea;
    QList<QDockWidget *> m_docks;
    Layout m_layout = Layout::Simple;
    ChangesView *m_changes;
    TimelineView *m_history;
    TimelineView *m_allVersions;
    PutAsideView *m_putAside;
    HelpView *m_help;
    ProjectFilesView *m_files; ///< File tree: the whole project, here or online, full width like the graph
    NotesView *m_notes;        ///< every note on this version's snapshots, grouped under each snapshot

    QList<core::VersionInfo> m_versions;
    QString m_versionsLoadedFor; // version + snapshot the list was loaded for
    bool m_loadingVersions = false;
    bool m_wasDeciding = false;
};

} // namespace gitease::ui
