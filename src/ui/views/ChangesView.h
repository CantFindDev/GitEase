#pragma once

#include "core/errors/UserFacingError.h"
#include "core/lfs/IgnoreList.h"
#include "core/model/BringIn.h"
#include "core/model/FileChange.h"
#include "core/model/FileTreeModel.h"
#include "core/model/LargeFileSetup.h"
#include "core/notes/Notes.h"
#include "ui/KeptWorkText.h"

#include <QHash>
#include <QSet>
#include <QWidget>

class QAbstractItemView;
class QCheckBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QLineEdit;
class QListView;
class QPushButton;
class QSlider;
class QTimer;
class QToolButton;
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

class EmptyState;
class StudioSelection;
class FileTableHeader;
class FileListControls;
class SearchField;
class SegmentedToggle;
class IconButton;
class Skeleton;
class PillButton;

class DiffView;
class NoticeBar;
class SnapshotComposer;

// "Changes" tab: changed files as a folder tree with checkboxes, a preview, and saving a snapshot.
class ChangesView final : public QWidget {
    Q_OBJECT
public:
    /// What you write about the next snapshot, for the page to give it the "#" file list.
    SnapshotComposer *composer() const { return m_composer; }
    /// Puts the keyboard in the file search, when there are files to search; false otherwise.
    bool focusSearch();
    /// Who a note written while saving can tag with "@".
    void setPeople(const QList<core::NotePerson> &people);
    /// The project tab's selection, told which file is picked here (docs/ui/03 §4).
    void setSelection(StudioSelection *selection) { m_selection = selection; }

    ChangesView(core::IGitBackend &backend, const platform::IPlatform &platform,
                app::AppSettings &settings, UndoPresenter undo, QWidget *parent = nullptr);
    /// Writes a draft still waiting for its pause, so closing never loses a half-written title.
    ~ChangesView() override;

    /// Advanced mode adds the snapshot tag's extra fields to the Save box.
    void setAdvancedMode(bool advanced);
    /// Reads the snapshot tags again, after the project's team tags changed.
    void refreshTags();
    /// The Changed files card's right-click menu: Put aside, the same as the button, and the project folder.
    void addCardActions(QMenu &menu);

signals:
    // A snapshot was saved with "Save and sync": the page runs the one Sync.
    void syncRequested();
    /// "Bring in ending-b first" on the other-version notice (docs/17 TA-5): `source` as
    /// IGitBackend::bringInVersion takes it, `shownName` the version's own name.
    void bringInRequested(const QString &source, const QString &shownName);

private:
    void onOpened();
    /// Keeps the composer's title and description in the project's local folder (docs/03).
    void saveDraft();
    void onStatusChanged();
    void updateWarnings();
    void updateCounts();
    // Shows the bulk bar and enables Discard for what is selected right now.
    void updateSelectionActions();
    void onListRebuilt();
    /// Shows what changed in the FMOD Studio project around `metadataFolder` (docs/16).
    void showFmodProject(const QString &metadataFolder);
    void onCurrentChanged(const QModelIndex &current);
    void loadPreview(bool pathChanged);

    void save(const QString &message, bool andSync);
    void saveFiles(const QString &message, const QList<core::FileChange> &files);
    bool checkForSecrets(QList<core::FileChange> &files);
    void offerBigFileStorage(const QList<core::FileChange> &files);
    void putAside();
    void updateDecisionButtons();
    // "Reserve this file so others don't change it" for projects that store big files separately.
    void loadLargeFileSetup();
    void updateReserveBar();
    /// The notice over the list while changed files are reserved by someone else (docs/17 TA-3):
    /// Put my change aside, or Keep it anyway.
    void updateHeldNotice();
    /// The notice over the list once a file changed lately in another version is changed here too
    /// (docs/17 TA-5): Bring in that version first, or Dismiss (remembered per file and version).
    void updateOtherVersionNotice();
    /// Reserves `path`, or gives it back when it is the person's own reservation. `fromRow` (a row's
    /// lock or menu) shows a problem in a window; otherwise the reserve bar above the preview tells it.
    void reserveOrGiveBack(const QString &path, bool fromRow);
    /// After a save stopped at somebody else's reservation: says so and offers to save the other files.
    void offerSavingTheRest(const QString &message, const QList<core::FileChange> &files, const core::UserFacingError &error);
    void decide(core::ConflictChoice choice);
    void openMergeEditor();
    QString yoursLabel() const;
    QString theirsLabel() const;
    // Offers "Undo" for an action whose previous state was kept under `ref`; Undo brings back only
    // `paths` when given (a folded backup holds earlier discards too).
    void offerBringBack(const QString &message, const QString &ref, const QStringList &paths = {});
    void askForIdentityThenSave(const QString &message);
    void confirmAndDiscard(const QList<core::FileChange> &files);
    void includeCaseRenames();
    void showContextMenu(const QPoint &position);
    /// The right-click menu for whatever is under `position` in `view` (the rows or the tiles).
    void showContextMenuIn(QAbstractItemView *view, const QPoint &position);

    /// Adds the "Leave out" submenu for the row at `path` to `menu`, with "Stop keeping this file…"
    /// when `saved`; picking one asks first through confirmLeaveOut().
    void addLeaveOutMenu(QMenu &menu, const QString &path, bool isFolder, bool saved);
    /// Lists what the project leaves out under the changes, or takes those rows away again.
    void setLeftOutShown(bool shown);
    /// Asks which files are left out and by which rule, while the eye is on; one question at a time.
    void loadLeftOut();
    /// The bar over the list saying which rule leaves out the selected row, with both ways back.
    void updateLeftOutBar();
    /// The right-click menu of a left-out row: both ways to bring it back, Open and Show in folder.
    void showLeftOutMenu(const QString &path, const QPoint &globalPosition);
    /// Brings back `path`: just it (an exception), or with `wholeRule` everything its rule leaves out.
    void bringBackLeftOut(const QString &path, bool wholeRule);
    /// Shows what leaving out `choice` touches and, once confirmed, writes it and saves it.
    /// `stopKeeping` pre-ticks no longer keeping the saved files it matches.
    void confirmLeaveOut(const core::IgnoreChoice &choice, bool stopKeeping);
    /// Opens `path` (repo-relative) in the built-in editor; read-only when someone else reserved it.
    void openInEditor(const QString &path);
    // Re-opens the folders the person had open, after a search or an arrangement changed the rows.
    void restoreExpansion();
    // Which files this project stores alongside itself, so the list can mark them.
    void updateStoredSeparately();

    /// Reads how big each changed file is on disk for the Size column. Skipped for very long lists,
    /// where the column is left out rather than stat every file on each refresh.
    void updateSizes();
    /// Chooses a file both sides changed and opens its choices as a menu at `globalPosition`, for
    /// the row's Decide… button. The menu offers exactly what the decision bar does.
    void showDecisionFor(const QModelIndex &index, const QPoint &globalPosition);

    QList<core::FileChange> selectedFiles() const;
    // Ticks or unticks every file in `files` at once, for the right-click menu on a selection.
    void setChecked(const QList<core::FileChange> &files, bool checked);
    void setActionRunning(bool running);

    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    core::RepositoryState &m_state;
    core::FileTreeModel &m_model;

    QLabel *m_collisionWarning;
    QWidget *m_renameBanner;
    QLabel *m_renameText;
    QCheckBox *m_selectAll;
    SearchField *m_search;
    FileListControls *m_arrange = nullptr; ///< Group by, List / Grid and the grid
    QHBoxLayout *m_searchRow = nullptr;
    QLabel *m_summary;
    QWidget *m_bulkBar;             // shown while several files are selected
    QLabel *m_bulkText;
    PillButton *m_discardSelected;  // Discard… for the selection, in the composer's action row
    PillButton *m_discardDeciding; // the same Discard… beside the count while the composer hides for decisions
    QTreeView *m_files;
    FileTableHeader *m_columns = nullptr; ///< the sortable column names above m_files
    QWidget *m_table = nullptr; ///< the file list and its column names in one outlined frame
    StudioSelection *m_selection = nullptr;
    EmptyState *m_emptyState;
    Skeleton *m_skeleton = nullptr; ///< file rows shown until the project's first status is read
    bool m_syncAfterSave = false;
    SnapshotComposer *m_composer;
    QTimer *m_draftTimer;          ///< waits for a pause in typing before the draft is written
    QString m_draftFolder;         ///< the local folder of the project the composer's draft belongs to
    QWidget *m_decisionButtons; // shown above the preview for a file both sides changed
    QLabel *m_decisionText;
    QPushButton *m_keepMine;
    QPushButton *m_keepTheirs;
    QPushButton *m_keepBoth;
    QPushButton *m_combine;
    QPushButton *m_keepBothFiles;
    /// The decision bar's buttons in the order Decide… lists them; null marks a separator.
    QList<QPushButton *> m_decisionChoices;
    NoticeBar *m_saveNotice = nullptr;   ///< a save stopped by somebody else's reservation, with "Save the other N"
    NoticeBar *m_heldNotice = nullptr;   ///< changed files someone else reserved
    QSet<QString> m_keptAnyway;          ///< held files the person chose to keep changing; shown again once they change no more
    NoticeBar *m_otherVersionNotice = nullptr; ///< changed files another version changed lately
    IconButton *m_showLeftOut = nullptr; ///< the eye: lists what the project leaves out as well
    NoticeBar *m_leftOutBar = nullptr;   ///< a left-out row is selected: its rule and the ways back
    QHash<QString, core::LeftOutMatch> m_leftOutRules; ///< left-out path (folders without '/') -> its rule
    bool m_leftOutLoading = false;  ///< a loadLeftOut question is on its way
    bool m_leftOutStale = false;    ///< the folder changed while it was: ask again when it answers
    QWidget *m_reserveBar;
    QLabel *m_reserveText;
    QPushButton *m_reserveButton;
    DiffView *m_preview;
    UndoPresenter m_undo;

    core::LargeFileSetup m_largeFiles; // which files this project stores separately
    QString m_setupHead;             // the snapshot m_largeFiles was read for
    QString m_currentPath;           // selected file; survives list refreshes
    QSet<QString> m_collapsedFolders; // folders the user closed; everything else starts open
    int m_previewRequest = 0;
    int m_runningActions = 0;        // save/discard/rename in flight
    app::AppSettings &m_settings;
};

} // namespace gitease::ui
