#pragma once

#include "core/host/Host.h"
#include "core/model/Servers.h"

#include "core/model/SnapshotTags.h"

#include "core/errors/UserFacingError.h"
#include "core/model/PutAsideEntry.h"
#include "ui/dialogs/ProjectSettingsDialog.h"

#include <QPointer>
#include <QDateTime>
#include <QWidget>

#include <functional>
#include <optional>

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
class RailFold;
class RailNav;
class RailTimeline;
class SearchField;
class VersionPicker;
class SegmentedToggle;
class ChangesView;
class HostSession;
class GitConsoleView;
class ActionsView;
class HelpView;
class NoticeBar;
class StudioSelection;
class NotesView;
class ActivityView;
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
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, HostSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);
    /// Stops every signal reaching the page first: its widgets are deleted after this runs, and a
    /// signal sent while they go would land on a page that is already half gone.
    ~RepositoryPage() override;

    // Passes Advanced mode on to the screens that show more in it (docs/01).
    void setAdvancedMode(bool advanced);
    /// The project's own settings: what it leaves out, big files, tags and conventions, sound tag.
    void openProjectSettings(ProjectSettingsDialog::Page page = ProjectSettingsDialog::Page::First);
    /// The main menu's Actions menu (docs/15): one entry per action of this project, then "New action…".
    void fillActionsMenu(QMenu &menu);
    /// Reads the project's servers again when its address or the server in use changed, and shows the
    /// switcher above Versions once there are two or more (docs/14).
    void loadServers();
    /// Fills the switcher's menu: each server, the one in use ticked, then "Servers…".
    void rebuildServerSwitch();
    /// Brings the section `name` on screen for the tutorial: "changes", "history" (the latest
    /// snapshot), "putAside"; any other name leaves it.
    void showSection(const QString &name);
    /// The section on screen, by the same names ("allVersions", "files", "notes", ... for the others).
    QString currentSection() const;
    /// Where the snapshot whose page is on screen stands in the version's history, 0 the newest; -1 when
    /// no snapshot's page is on screen. The tutorial uses it to tell an older snapshot from the newest.
    int chosenSnapshotPlace() const;
    /// Puts the page of the snapshot at `place` (0 the newest of the version) on screen; false when there is none.
    bool chooseSnapshotPlace(int place);
    /// How many notes the version's snapshots have.
    int noteCount() const;
    core::IGitBackend &backend() const { return m_backend; }

signals:
    /// Another section came on screen.
    void sectionChanged();

private:
    /// Whether the project's online copy needs a sign-in that isn't there: a connection signed out
    /// (GitCredentials::needsSignIn), or a site GitEase knows (gitlab.com) the profile isn't connected to.
    bool needsSignIn() const;
    /// Whether the project is online on a site this profile's kind doesn't sign in to (a GitHub profile
    /// on a GitLab project, or the other way round): it works offline and another profile is offered.
    bool wrongProfile() const;
    /// The host of an https project on a server of its own that the profile isn't connected to; may be
    /// a GitLab, so connecting is offered without stopping anything. Invalid otherwise.
    core::Host unconnectedServer() const;
    /// Shows the "sign in to use the online features" bar while needsSignIn() or unconnectedServer().
    void updateSignInNotice();
    /// Signs in to the host the project is online at, connecting it to the profile first when it
    /// isn't (gitlab.com directly, a server of its own after "Where is your team's GitLab?").
    void signInToProjectHost();

public:

private:
    enum Tab { ChangesTab, HistoryTab, AllVersionsTab, PutAsideTab, HelpTab, FilesTab, NotesTab, ReservedTab, ConsoleTab, ActionsTab, ActivityTab };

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
    // The fold over the rail's foot: which sections it holds, which is on screen, and its dot.
    void updateRailFold();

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
    /// Shows or hides the "changed online" warning from the last online check.
    void updateClashNotice();
    /// Looks at the project's top folder and offers to leave out what its kind of project makes by
    /// itself, unless .gitignore already does or the person said no before.
    void suggestIgnoreTemplate();
    /// Reads the project's conventions and tags from .gitease/config.json, falling back to the
    /// central lists and then GitEase's own, and makes them known.
    void loadTagLists();
    /// Tells the team this person's status through the online copy (docs/08).
    void sharePresence();
    /// Lists the copies equal to their online version and forgets them when the person agrees.
    void tidyCopies();
    /// Shows a running sync's stage on the button, the progress line and the Stop button.
    void showSyncStage(const QString &stage, int count, int percent);
    /// Puts the Sync button and everything around it back to rest after a sync ended.
    void endSyncDisplay();
    bool offerBigFileStorage(const core::UserFacingError &error);
    void checkOnline();
    /// After a check found new snapshots online: downloads their big files in the background, when
    /// Settings allow it, showing only the progress line and its tooltip (docs/17 TA-1).
    void downloadBigFilesAhead();
    /// Reserves the changed files the project reserves by themselves (docs/17 TA-3); quiet.
    void reserveChangedFiles();
    /// Once a week, when Settings allow it, quietly clears the project's older big files (docs/17 TA-2).
    void clearOldBigFilesWhenDue();

    void switchVersion(const QString &name);
    /// Covers the rail, History and All versions with skeletons until `version` has loaded.
    void showSwitching(const QString &version);
    /// Takes those skeletons away, for a switch that did not happen.
    void endSwitching();
    void startNewVersion();
    void renameCurrentVersion();
    /// Asks for a new name for the version `name` and renames it.
    void renameVersionNamed(const QString &name);
    /// After guard_renameMainOnline: offers to rename `version` to `name` on the project's host itself
    /// (GitHub's own rename, or GitLab's API), then here. False when the host isn't connected or nobody
    /// is signed in there.
    bool renameMainOnHost(const QString &version, const QString &name);
    /// The connection whose host this project is online at, or none (SSH, not online, not connected).
    HostSession *onlineSession() const;
    /// Adds "Colour of <name>" with the lane colours and "Chosen for it" to `menu`.
    void addVersionColorMenu(QMenu &menu, const QString &name);
    /// Asks before deleting the version `name`, which must already be part of the current one.
    void confirmDeleteVersion(const QString &name);
    /// Right-click on a version in the picker: switch to it, bring it in, rename, colour or delete it.
    void showVersionMenu(const QString &name, const QPoint &globalPosition);
    /// Brings `name` (a version, or "<remote>:<version>" from another server, shown as `shownName`) in.
    void bringIn(const QString &name, const QString &shownName = {});
    /// Opens the line-up window with `ticked` switched on and lines the chosen versions up.
    void lineUp(const QStringList &ticked = {});
    /// Asks whether lining `versions` up uploads them: true uploads, false keeps them on this
    /// computer, nothing when the question was closed.
    std::optional<bool> askLineUpUpload(const QStringList &versions);

    app::AppSettings &m_settings;
    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    HostSession &m_session;
    PillButton *m_sync;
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
    QString m_aheadWords;           ///< what is being downloaded ahead, for the Sync tooltip; empty when nothing is
    VersionPicker *m_versionPicker;
    PillButton *m_serverSwitch = nullptr;  ///< "On GitHub ▾": which server this computer syncs with
    QMenu *m_serverMenu = nullptr;
    QList<core::ServerInfo> m_servers;
    QString m_serversLoadedFor;            ///< the address and server they were read for
    QMenu *m_bringInMenu;
    QMenu *m_moreMenu;
    QLabel *m_versionHint;
    NoticeBar *m_visitNotice;
    NoticeBar *m_lockNotice = nullptr;     ///< someone else is fixing online snapshots; Sync waits (docs/13)
    NoticeBar *m_adoptNotice = nullptr;    ///< said once: existing versions became this person's copies (docs/03)
    NoticeBar *m_copyNotice = nullptr;     ///< a backup copy the last Sync couldn't update (docs/14)
    NoticeBar *m_renameNotice = nullptr;   ///< said once: a teammate renamed a version and this copy followed (docs/14)
    NoticeBar *m_templateNotice = nullptr; ///< "This looks like a Unity project. Leave out…?" (docs/04)
    QString m_suggestedTemplate;           ///< the kind of project the notice is about
    QString m_myEmail;                     ///< whose work never plays a tag
    QTimer *m_presenceTimer = nullptr;     ///< the heartbeat that keeps this person shown online
    class ProducerTagPlayer *m_producerTags = nullptr;
    NoticeBar *m_signInNotice = nullptr; ///< online on a host not signed in to: the online features wait
    QPushButton *m_signInButton = nullptr; ///< the bar's Sign in… / Connect… / Switch profile…
    QPushButton *m_declineServerButton = nullptr; ///< "Don't ask again", only beside Connect…
    NoticeBar *m_clashNotice = nullptr; ///< files changed online that the person is working on too (docs/08)
    QStringList m_dismissedClashes;     ///< the paths "Not now" was chosen for; a different set shows again
    NoticeBar *m_ignoreNotice; ///< .gitignore was changed by hand: save it on its own, or undo
    NoticeBar *m_decisionNotice;
    NoticeBar *m_undoNotice;
    /// One action that can still be undone, newest last (multi-level undo).
    struct UndoStep {
        quint64 id;
        QString message;
        std::function<void()> undo;
        QDateTime when;
    };
    static constexpr qsizetype kUndoSteps = 10;
    QList<UndoStep> m_undoSteps;
    quint64 m_undoCounter = 0;
    /// Runs and forgets the undo step `id`; each step checks for itself that undoing is still safe.
    void runUndo(quint64 id);
    /// Lists the undo steps in `menu`, newest first; without the newest when the bar already offers it.
    void fillUndoMenu(QMenu &menu, bool skipNewest);
    bool m_undoRunning = false;
    RailNav *m_tabBar; // the rail's sections; the page drives it the way it drove the big tabs
    RailFold *m_railFold = nullptr; // folds the rail's foot sections away; the profile row stays
    RailTimeline *m_timeline;       // the rail's list: Changed files, then this version's history
    SegmentedToggle *m_viewToggle;  // Timeline | Activity | All versions | File tree, always on screen (docs/ui/04 §2)
    /// One screen at a time, chosen from the rail. A screen's regions move inside it; nothing can
    /// be added to it, floated out of it or shown beside another screen (docs/07, strict layout).
    QStackedWidget *m_screens;
    ChangesView *m_changes;
    TimelineView *m_history;
    TimelineView *m_allVersions;
    PutAsideView *m_putAside;
    HelpView *m_help;
    ProjectFilesView *m_files; ///< File tree: the whole project, here or online, full width like the graph
    ActivityView *m_activity = nullptr; ///< Activity: who saved how much and how steadily, full width
    NotesView *m_notes;
    StudioSelection *m_selection; ///< what is picked in this tab, shared by its screens (docs/ui/03 §4)
    ReservedFilesView *m_reserved; ///< every reservation in the project (docs/ui/05 §7)
    GitConsoleView *m_console;     ///< Advanced mode only
    ActionsView *m_actionsView;    ///< Advanced mode only (docs/15)
    bool m_consoleAvailable = false;
    bool m_notesScoped = false; ///< Notes is being opened on one snapshot's notes, not all of them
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
