#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/BringIn.h"
#include "core/model/FileChange.h"
#include "core/model/LargeFileSetup.h"
#include "core/notes/Notes.h"
#include "ui/KeptWorkText.h"

#include <QSet>

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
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

signals:
    // A snapshot was saved with "Save and sync": the page runs the one Sync.
    void syncRequested();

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
    void onCurrentChanged(const QModelIndex &current);
    void loadPreview(bool pathChanged);

    void save(const QString &message, bool andSync);
    void saveFiles(const QString &message, const QList<core::FileChange> &files);
    void offerBigFileStorage(const QList<core::FileChange> &files);
    void putAside();
    void updateDecisionButtons();
    // "Reserve this file so others don't change it" for projects that store big files separately.
    void loadLargeFileSetup();
    void updateReserveBar();
    void reserveOrGiveBack();
    /// After a save stopped at somebody else's reservation: says so and offers to save the other files.
    void offerSavingTheRest(const QString &message, const QList<core::FileChange> &files, const core::UserFacingError &error);
    void decide(core::ConflictChoice choice);
    void openMergeEditor();
    QString yoursLabel() const;
    QString theirsLabel() const;
    // Offers "Undo" for an action whose previous state was kept under `ref`.
    void offerBringBack(const QString &message, const QString &ref);
    void askForIdentityThenSave(const QString &message);
    void confirmAndDiscard(const QList<core::FileChange> &files);
    void includeCaseRenames();
    void showContextMenu(const QPoint &position);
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
    SegmentedToggle *m_arrangement;
    QLabel *m_summary;
    QWidget *m_bulkBar;             // shown while several files are selected
    QLabel *m_bulkText;
    PillButton *m_discardSelected;  // Discard… for the selection, in the composer's action row
    PillButton *m_discardDeciding; // the same Discard… beside the count while the composer hides for decisions
    QTreeView *m_files;
    FileTableHeader *m_columns = nullptr; ///< the sortable column names above m_files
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
};

} // namespace gitease::ui
