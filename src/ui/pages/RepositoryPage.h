#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/PutAsideEntry.h"

#include <QPointer>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace gitease::core {
class GitOperation;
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

class IconButton;
class InlineSpinner;
class PillButton;
class ProgressLine;
class RailNav;
class RailTimeline;
class SearchField;
class VersionPicker;
class SegmentedToggle;
class ChangesView;
class GitHubSession;
class GitConsoleView;
class HelpView;
class NoticeBar;
class StudioSelection;
class NotesView;
class ProjectFilesView;
class PutAsideView;
class ReservedFilesView;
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

private:
    enum Tab { ChangesTab, HistoryTab, AllVersionsTab, PutAsideTab, HelpTab, FilesTab, NotesTab, ReservedTab, ConsoleTab };

    /// Shows or hides the Git console section with Advanced mode; hidden, it is gone, not greyed.
    void setConsoleAvailable(bool available);
    /// Follows a "#file" reference from a note: to the file in that note's snapshot when the
    /// snapshot changed it, otherwise to the file in the File tree (NT-2).
    void followFileRef(const QString &path, const QString &snapshotId);

protected:
    /// The page on screen answers the note cards' "is this file still here?" (NoteCard::setFileExists).
    void showEvent(QShowEvent *event) override;
    /// Adds the project-wide keyboard shortcuts (ui::Shortcuts, scope Project).
    void addShortcuts();
    /// Moves the keyboard to the next region (rail, workspace, Inspector), or the previous one.
    void focusRegion(int step);
    /// Shows how many files are reserved on the Reserved files card.
    void updateReservedBadge();

    void onOpened();
    void onStatusChanged();
    void showTab(int index);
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
    /// Shows a running sync's stage on the button, the progress line and the Stop button.
    void showSyncStage(const QString &stage, int count, int percent);
    /// Puts the Sync button and everything around it back to rest after a sync ended.
    void endSyncDisplay();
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
    InlineSpinner *m_syncSpinner = nullptr;   ///< beside the button while a sync runs
    IconButton *m_syncStop = nullptr;         ///< only while stopping is safe: checking and uploading
    ProgressLine *m_syncProgress = nullptr;
    QLabel *m_syncHint = nullptr;             ///< why Sync is disabled, visible without hovering (docs/ui/08 §4)
    NoticeBar *m_syncNotice = nullptr;        ///< offline, or a sync that was stopped
    QPointer<core::GitOperation> m_syncing;
    QString m_syncStage;
    int m_syncCount = 0;
    bool m_showingDone = false;     ///< "Up to date" is on the button for its 1.5 s
    QTimer *m_checkTimer;
    QString m_lastCheckProblem;
    VersionPicker *m_versionPicker;
    QMenu *m_bringInMenu;
    QMenu *m_moreMenu;
    QLabel *m_versionHint;
    NoticeBar *m_visitNotice;
    NoticeBar *m_ignoreNotice; ///< .gitignore was changed by hand: save it on its own, or undo
    NoticeBar *m_decisionNotice;
    NoticeBar *m_undoNotice;
    bool m_undoRunning = false;
    RailNav *m_tabBar; // the rail's sections; the page drives it the way it drove the big tabs
    RailTimeline *m_timeline;       // the rail's list: Changed files, then this version's history
    SegmentedToggle *m_viewToggle;  // Timeline | All versions | File tree, always on screen (docs/ui/04 §2)
    /// One screen at a time, chosen from the rail. A screen's regions move inside it; nothing can
    /// be added to it, floated out of it or shown beside another screen (docs/07, strict layout).
    QStackedWidget *m_screens;
    ChangesView *m_changes;
    TimelineView *m_history;
    TimelineView *m_allVersions;
    PutAsideView *m_putAside;
    HelpView *m_help;
    ProjectFilesView *m_files; ///< File tree: the whole project, here or online, full width like the graph
    NotesView *m_notes;
    StudioSelection *m_selection; ///< what is picked in this tab, shared by its screens (docs/ui/03 §4)
    ReservedFilesView *m_reserved; ///< every reservation in the project (docs/ui/05 §7)
    GitConsoleView *m_console;     ///< Advanced mode only
    bool m_consoleAvailable = false;
    QPushButton *m_undoButton = nullptr; ///< the undo bar's Undo, which Ctrl+Z presses
    SearchField *m_railSearch = nullptr;
    QWidget *m_rail = nullptr;      ///< the rail, one of the three regions F6 moves between

    QStringList m_projectFiles; ///< every file in the project folder, for "#" in notes
    QHash<QString, bool> m_fileThere; ///< whether a referenced file is in the folder, until the next status
    QList<core::VersionInfo> m_versions;
    QString m_versionsLoadedFor; // version + snapshot the list was loaded for
    bool m_loadingVersions = false;
    bool m_wasDeciding = false;
};

} // namespace gitease::ui
