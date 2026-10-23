#pragma once

#include "core/model/FileChange.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/Snapshot.h"
#include "ui/KeptWorkText.h"

#include "core/notes/Notes.h"

#include <QPointer>
#include <QWidget>

#include <functional>

class QAbstractItemView;
class QComboBox;
class QHBoxLayout;
class QCheckBox;
class QLabel;
class QScrollArea;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;
class QTreeView;

namespace gitease::core {
class FileTreeModel;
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

class Switch;

class FlowLayout;

class MentionCompleter;
class StudioSelection;

class DiffView;
class FloatingPanel;
class Avatar;
class Chip;
class GraphView;
class FileRefCompleter;
class FileListControls;
class Skeleton;
class PillButton;
class SearchField;
class SegmentedToggle;
class TimelineModel;

// A list of snapshots; selecting one shows what it changed, with buttons for what you can do with it
// (go back to it, start a new version from it, ...). Two flavours:
//  - CurrentVersion: the history of the version you're on, one straight line in its color;
//  - AllVersions: every version at once, each on its own line with the snapshots it is built from.
class TimelineView final : public QWidget {
    Q_OBJECT
public:
    enum class Mode { CurrentVersion, AllVersions };

    TimelineView(core::IGitBackend &backend, const platform::IPlatform &platform, Mode mode,
                 app::AppSettings &settings, QWidget *parent = nullptr);

    // Loads lazily: only while the tab is visible, and again when something changed.
    void setActive(bool active);
    /// Covers the snapshots with a skeleton until `version`'s have loaded (a switch started).
    void beginSwitch(const QString &version);
    /// Takes the skeleton away again, for a switch that did not happen.
    void endSwitch();

    // Advanced mode adds what a Git user wants to see: the snapshot's short id and its refs
    // (docs/01). It also decides whether kept work can be thrown away.
    /// The project tab's selection: a file picked in another screen stays picked here when the
    /// chosen snapshot changed it too (docs/ui/03 §4).
    void setSelection(StudioSelection *selection) { m_selection = selection; }
    /// Who a note written here can tag with "@".
    void setPeople(const QList<core::NotePerson> &people);
    /// Turns a note's userId into its writer's email, so avatars match the rail's; may answer empty.
    void setEmailLookup(std::function<QString(const QString &)> emailFor) { m_emailFor = std::move(emailFor); }
    void setAdvancedMode(bool advanced);

    // Hides the view's own list of snapshots, for when the Timeline rail is the list and this view
    // only shows the chosen snapshot (docs/ui/05 §2).
    void setListVisible(bool visible);
    // Shows a snapshot, or kept work by its ref, as if it had been picked in the list. Works before
    // the timeline has loaded: the choice is kept until it has.
    void showSnapshotById(const QString &snapshotId);
    /// The id of the snapshot whose page is shown; empty for none, kept work or one not got yet.
    QString shownSnapshotId() const;
    void showKeptByRef(const QString &ref);

    /// Where a finished bring-back offers its Undo.
    void setUndoPresenter(UndoPresenter undo) { m_undo = std::move(undo); }
    /// Shows a snapshot the online copy has and this computer hasn't got yet: what it changed,
    /// read-only, marked "Not got yet", with the rail's Sync as its one action.
    void showIncoming(const core::Snapshot &snapshot);
    // Opens the chosen row's menu at `globalPosition`: the same actions its buttons offer.
    void showMenuForSelection(const QPoint &globalPosition);
    /// Where the "#" file list comes from: the files to offer first, then every project file.
    void setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles);
    /// Shows snapshot `snapshotId` with `path` chosen in its files; when the snapshot did not change
    /// that file, says so with fileNotInSnapshot instead.
    void showSnapshotFile(const QString &snapshotId, const QString &path);
    /// The saved snapshot on screen, for notes left on its files; empty for put-aside work and for
    /// snapshots not got yet.
    core::Snapshot shownSnapshot() const;
    /// What the Sync button says and does now, the same as the rail's, for incoming snapshots.
    void setSync(const QString &text, const QString &iconName, bool enabled, const QString &toolTip);

protected:
    /// Esc in the note box closes it, keeping what was written as a draft.
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    /// Sync was pressed on an incoming snapshot.
    void syncRequested();
    /// showSnapshotFile's file is not among the snapshot's changed files.
    void fileNotInSnapshot(const QString &path);
    /// "Line up with …" was chosen on a snapshot of `version`; the page opens the line-up window
    /// with it switched on.
    void lineUpRequested(const QStringList &versions);
    /// "View N notes" was pressed on a snapshot: Notes shows its notes on their own.
    void notesRequested(const QString &snapshotId);

private:
    struct RowAction {
        QString text;
        QString toolTip;
        std::function<void()> run;
        QString icon; // the logical icon name shown on the button
        /// Bring back is the one thing a put-aside entry is looked at for; Forget cannot be undone.
        enum class Weight { Normal, Primary, Danger } weight = Weight::Normal;
        /// Which line of buttons it sits on: what to do with the snapshot, then changing its wording.
        enum class Line { Snapshot, Wording } line = Line::Snapshot;
        QString tourAnchor; ///< names its button for the tutorial (ui::markTourAnchor)
    };

    /// What the header over the files says about the chosen snapshot, kept work or online snapshot
    /// (docs/ui/05 §2-3): the title, who and when, and anything worth knowing about it.
    struct Header {
        QString title;
        QString original;           ///< the snapshot's own title when a correction replaces it, struck through
        bool kept = false;          ///< drawn with the put-aside glyph in the kept-work colour
        QString author;
        QString email;
        QString meta;               ///< "Mat Newman · Tue 14:02 · 3 days ago · on main"
        bool notUploaded = false;
        bool notGotYet = false;     ///< online only: Sync brings it in
        QString shortId;            ///< Advanced mode only
        QString description;        ///< everything after the title; the card is hidden when empty
        QString facts;              ///< how its version relates to others, or where it came from
    };
    void showHeader(const Header &header);
    QLabel *m_originalTitle = nullptr; ///< the title a correction replaced, struck through
    /// "6 files" over the file table, once the files are in.
    void updateFileCount();

    void onOpened();
    void onStatusChanged();
    void reloadIfNeeded();
    void reload();
    void updateHeading();
    // Chooses between the timeline, "nothing saved yet" and "nothing matches your search".
    void updateEmptyState();
    void showSnapshot(const QModelIndex &index);
    void showFilePreview(const QModelIndex &index);
    void updateRestoreButton();
    void showFileContextMenu(const QPoint &position);
    /// The right-click menu for the file under `position` in `view` (the rows or the grid).
    void showFileContextMenuIn(QAbstractItemView *view, const QPoint &position);
    void showTimelineMenu(const QPoint &position);
    void showRowMenu(int row, const QPoint &globalPosition);
    void selectRow(int row);
    // Refills the version dropdown from the graph, keeping what was chosen while it still exists.
    void updateVersionFocus();
    // "All versions": how the version a snapshot belongs to relates to the one being worked on.
    QString versionFacts(int row) const;
    QString currentVersionName() const;
    void switchTo(const QString &version);
    void bringIn(const QString &version);
    /// Asks, then puts `files` back to how they were in the shown snapshot as one new snapshot.
    void confirmAndRestore(const QList<core::FileChange> &files);
    /// The files picked in the snapshot's list (a folder counts as every file inside), each once.
    QList<core::FileChange> selectedFiles() const;
    QList<RowAction> actionsForRow(int row);
    /// Shows the "Leave a note" box only for a saved snapshot of the version being worked on, and
    /// names the chosen file in its "about this file" switch.
    void updateNoteBox();
    /// Shows the note box in place of the "Leave note" button and puts the caret in it.
    void openNoteBox();
    /// Hides the note box; text in it stays as a draft that reopening shows again (NT-1).
    void closeNoteBox();
    /// Lists the chosen snapshot's notes under its details, grouped by the file each is about.
    void updateNotesByFile();
    /// Saves what is written in the note box as a note on the shown snapshot.
    void postNote();
    void rebuildActionButtons(int row);

    app::AppSettings &m_settings;
    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    core::RepositoryState &m_state;
    StudioSelection *m_selection = nullptr;
    Mode m_mode;
    TimelineModel *m_model;
    core::FileTreeModel *m_files;
    UndoPresenter m_undo;

    QLabel *m_heading;
    QLineEdit *m_search = nullptr; // History only: finding one snapshot among hundreds
    QStackedWidget *m_stack;
    Skeleton *m_switchCover = nullptr;
    QString m_switchTarget; ///< the version a switch is going to; its first load ends the skeleton
    QListView *m_list;      // the history of one version: one straight line
    GraphView *m_graph = nullptr; // "All versions": the canvas, built only for that mode
    QComboBox *m_versionFocus = nullptr;  // "All versions": which version is brought forward
    FloatingPanel *m_inspector = nullptr; // "All versions": the chosen card's details, over the canvas
    QList<core::VersionInfo> m_versions;
    QLabel *m_emptyState;
    QLabel *m_snapshotTitle;
    QLabel *m_kindIcon;          ///< the put-aside glyph beside kept work's title
    Avatar *m_avatar;
    QLabel *m_meta;
    Chip *m_notUploaded;
    Chip *m_notGotYet;          ///< "Not got yet" on an incoming snapshot
    QLabel *m_shortId;
    QWidget *m_descriptionCard;
    QLabel *m_description;
    QLabel *m_facts;
    std::function<QString(const QString &)> m_emailFor;
    MentionCompleter *m_noteMentions = nullptr;
    SearchField *m_fileSearch;
    FileListControls *m_fileArrange = nullptr; ///< Group by, List / Grid and the grid for the snapshot's files
    QWidget *m_actions;
    FlowLayout *m_actionsLayout; ///< wraps onto more lines rather than widening the details pane
    QWidget *m_hereLine; ///< "Your project folder is this snapshot right now", above the buttons
    class TagStrip *m_tagStrip = nullptr; ///< the shown snapshot's tags and the (+) that changes them
    std::function<void()> m_showTags; ///< shows the shown snapshot's tags on m_tagStrip
    QLabel *m_filesLabel;
    QTreeView *m_fileTree;
    PillButton *m_restore;
    QWidget *m_restoreBar = nullptr; ///< holds m_restore under the Inspector's details
    QWidget *m_leaveNoteRow;    ///< the single [Add note] button under the details (owner feedback 2026-10-01)
    PillButton *m_leaveNote;    ///< opens the note box; reads "Edit note (draft)" while a draft waits
    PillButton *m_viewNotes = nullptr; ///< "View 2 notes": the snapshot's notes on their own in Notes
    QString m_noteFor;          ///< the snapshot the note box belongs to; another one empties it
    bool m_noteOpen = false;
    FileRefCompleter *m_noteRefs = nullptr;
    Skeleton *m_filesSkeleton = nullptr; ///< file rows while a snapshot's files load
    Skeleton *m_detailsSkeleton = nullptr; ///< the whole details pane until the first snapshot is shown
    QString m_wantedFile;       ///< showSnapshotFile's file, chosen once the snapshot's files are in
    /// Chooses m_wantedFile among `files` when it is there, or reports it missing; true when chosen.
    bool takeWantedFile(const QList<core::FileChange> &files);
    QWidget *m_noteBox;         ///< the note being written under the snapshot's details (docs/06)
    QLineEdit *m_noteText;
    Switch *m_noteAboutFile; ///< ticked: the note is about the chosen file, not the whole snapshot
    QPushButton *m_notePost;
    DiffView *m_preview;

    QWidget *m_left = nullptr; // the heading, search and list; hidden when the rail is the list
    QString m_wantedKeptRef;   // kept work asked for before the timeline had loaded
    bool m_active = false;
    bool m_needsReload = true;
    bool m_loading = false;
    QString m_lastHead;
    QString m_lastVersion;
    QString m_lastTips;
    core::Snapshot m_snapshot;   // the selected snapshot
    core::PutAsideEntry m_kept;  // the selected kept work, when a red row is selected
    bool m_showingKept = false;
    QString m_syncText;
    QString m_syncIcon;
    QString m_syncTip;
    bool m_syncEnabled = false;
    QPointer<PillButton> m_incomingSync; ///< the Sync button while an incoming snapshot is shown
    bool m_showingIncoming = false; ///< an online snapshot from the rail is on screen, not a history row
    QString m_selectedFilePath;  // survives switching between snapshots
    int m_request = 0;
};

} // namespace gitease::ui
