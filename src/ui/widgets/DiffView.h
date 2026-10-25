#pragma once

#include "core/model/FileDiff.h"
#include "core/model/Snapshot.h"
#include "core/notes/Notes.h"
#include "core/preview/FmodProject.h"

#include <QHash>
#include <QPointer>

#include <functional>
#include <QWidget>

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QScrollArea;
class QSplitter;
class QStackedWidget;
class QTextBrowser;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace gitease::app {
class AppSettings;
}

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class BinaryCard;
class FileRefCompleter;
class IconButton;
class ImageCompareView;
class Skeleton;
class PillButton;
class ModelCompareView;
class ShaderGraphView;
class FmodChangesView;
class TextDiffView;
class VideoCompareView;
class AudioCompareView;
class MidiRollView;
class ZoomControls;

/// The Inspector (docs/ui/06): one file, large. A header naming the file and where it stands, the
/// viewer that suits it, and below a movable split the file's details. Every screen's Content
/// Viewer is one of these; the class keeps its old name so the screens did not have to change.
class DiffView final : public QWidget {
    Q_OBJECT
public:
    /// How a file is stored, as far as the screen showing it knows.
    enum class Storage { Unknown, Separately, Normally };

    /// `settings` remembers per kind of file whether it is shown rendered, and the split; passing
    /// nothing means those choices last as long as the window does.
    explicit DiffView(app::AppSettings *settings = nullptr, QWidget *parent = nullptr);

    /// Offers "Edit here…" in the ⋯ menu for a file on disk; `edit` gets its absolute path.
    void setEditHandler(std::function<void(const QString &absolutePath)> edit) { m_edit = std::move(edit); }

    /// The file the Inspector is about. An empty path hides the header, for when nothing is chosen.
    void setPath(const QString &repoRelativePath);
    /// Where the notes about files come from (docs/06): the open file's notes show under its
    /// details, and follow the state as notes are read again. Null shows none.
    void setNotesSource(const core::RepositoryState *state);
    /// Which snapshot a note left on the open file is saved with: the one on screen, or the latest
    /// one; a target with no id hides "Leave a note on this file" (NT-3).
    void setNoteTarget(std::function<core::Snapshot()> target) { m_noteTarget = std::move(target); }
    /// Which notes about the open file show: a snapshot's own, or the ones waiting for the next save.
    /// Unset shows every note about the file across the history (the File tree).
    void setNotesScope(std::function<QList<core::Note>(const QString &path)> notesFor);
    /// Notes written here wait on disk and go with the next save of the file (Changed files, NT-3)
    /// instead of going on a saved snapshot.
    void setHoldsNotes(bool hold);
    /// Where the "#" file list comes from: the files to offer first, then every project file.
    void setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles);

    /// Where the project folder is, asked when needed so the file can be opened; `platform` also
    /// allows showing it in the file manager. Without a folder neither is offered.
    void setProjectFolder(std::function<QString()> root, const platform::IPlatform *platform = nullptr);
    /// How the current file is stored; shown as the Stored detail. Reset by every new path.
    void setStorage(Storage storage);
    /// Puts `widget` under the details, e.g. the reservation bar. The Inspector does not own it.
    void setDetailsExtra(QWidget *widget);
    /// Lets the Inspector show the file's own versions (docs/ui/06 §4), read through `backend`.
    /// Only for screens whose files are the project folder's; null hides the section.
    void setFileVersions(core::IGitBackend *backend);
    /// Reads both sides of the FMOD project with the Metadata folder given, as the screen shows its change
    /// (a snapshot against the one before, or the project folder against the latest), so a built bank can
    /// say what changed inside it (docs/16). Unset for screens that show no change.
    using FmodLoader = std::function<void(const QString &metadataFolder, std::function<void(const core::FmodFiles &)>)>;
    void setFmodLoader(FmodLoader loader) { m_fmodLoader = std::move(loader); }
    /// Where a snapshot's own version of a file is read from for the card's picture, for views that
    /// show snapshots without the versions list.
    void setPictureSource(core::IGitBackend *backend) { m_pictureSource = backend; }
    /// Hides the pop-out and close buttons, for the Inspector inside a pop-out window.
    void setPoppedOut(bool poppedOut);

    /// Nothing chosen: "Pick a file to see it here".
    void showEmpty();
    /// A folder is chosen: its name, how many changed files are inside (every file, when
    /// `countsEveryFile`), and the biggest of `filesInside` (repository-relative) that have a
    /// picture, as a grid of thumbnails.
    void showFolder(const QString &repoRelativePath, int changedInside, const QStringList &filesInside = {},
                    bool countsEveryFile = false);
    void showMessage(const QString &title, const QString &details = {});
    /// The header stays; a spinner appears only if loading takes longer than a moment.
    void showLoading();
    /// Loading failed: the file's card with "GitEase couldn't show this file" and the error's code.
    void showFailed(const QString &title, const QString &message, const QString &code);
    void showDiff(const core::FileDiff &diff);
    /// An FMOD Studio project's row is chosen (docs/16): the header names the project around
    /// `metadataFolder`, and the viewer waits for showFmodChanges.
    void showFmodProject(const QString &metadataFolder);
    /// Lists what changed between the two sides of the project chosen with showFmodProject;
    /// `changedFiles` (repository-relative) tell whether its built banks were built again; `backend`
    /// lets its events be heard through FMOD Studio.
    void showFmodChanges(const core::FmodFiles &files, const QStringList &changedFiles = {}, core::IGitBackend *backend = nullptr);

signals:
    /// The ✕ in the header was pressed; the screen clears its file selection.
    void closeRequested();

protected:
    /// Esc in the note box closes it, keeping the draft.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Shows `diff` in the header, the viewer and the details, leaving the versions section alone.
    void presentDiff(const core::FileDiff &diff);
    /// Puts the versions section back on "Now" for the screen's file, reading its history once.
    void resetVersions();
    /// Writes out the first few past versions of a picture, model or video, for their thumbnails.
    void extractVersionPictures();
    /// Puts each version's thumbnail beside it in the picker, as far as they are ready.
    void updateVersionIcons();
    /// Shows the notes about the current file under its details, newest last, or hides the section.
    void updateNotes();
    /// Shows the note box in place of "Leave note"; closing keeps what was written as a draft.
    void openNoteBox();
    void closeNoteBox();
    /// Saves the note about the open file with the snapshot setNoteTarget names.
    void postNote();
    /// Puts a waiting note's words in the note box; posting then changes that note.
    void editHeldNote(const core::Note &note);
    /// Asks, then removes a waiting note, which was never saved.
    void removeHeldNote(const core::Note &note);
    /// Fills the version picker from m_history, with "Now" first.
    void fillVersionPicker();
    /// Shows the version at `index` of the picker against now; 0 is the screen's own view.
    void pickVersion(int index);
    /// The snapshot picked in the version picker, or null for "Now".
    const core::FileVersion *pickedVersion() const;
    /// Puts the Rendered / Changes pair on screen for a file GitEase can render.
    void updateRenderToggle();
    /// Draws the current file the chosen way.
    void showChosenView();
    /// Shows the card for the current file with `note` under its sizes.
    void showCard(const QString &note);
    /// Writes the snapshot's own version of the file to a temporary copy for the card's picture.
    void loadCardVersion();
    /// Puts the card's picture, and an Unreal asset's exact kind, on the card once they are known.
    void showCardPicture();
    /// Fills the details section from the current file, hiding rows with nothing to say.
    void updateDetails();
    /// Looks up, away from the interface's thread, which FMOD events play the current file when it is in
    /// an FMOD project's Assets folder, or which bank and events a built bank holds (docs/16), and shows
    /// them in the details.
    void findFmodEvents();
    /// Puts the current thumbnail of each of m_folderPictures in its tile.
    void fillFolderGrid();
    /// The zoom of the picture or 3D viewer on screen (1 = life size for a picture, the fitted view
    /// for a model); 0 when neither is shown.
    qreal viewerZoom() const;
    /// Zooms whichever of the two is on screen; 0 fits.
    void setViewerZoom(qreal zoom);
    /// Gives the versions and details the room they need, up to a share of the height, until the
    /// person drags the split themselves.
    void fitLower();
    /// Shows the zoom readout for pictures, with the scale they are drawn at.
    void updateZoomReadout();
    /// Puts a sentence on the message page, with an icon or the spinner above it.
    void showNotice(const QString &iconName, const QString &title, const QString &details);
    /// Stops a playing video and lets go of a loaded model, unless that is what `next` is.
    void releaseMedia(QWidget *next);
    /// Opens the current file in its own window (docs/ui/06 §2).
    void popOut();
    /// The current file in the project folder, or empty when it is not there.
    QString fileOnDisk() const;
    /// The video and 3D viewers, made the first time one is needed.
    VideoCompareView *videoView();
    AudioCompareView *audioView();
    MidiRollView *midiView();
    ModelCompareView *modelView();
    ShaderGraphView *shaderGraphView();
    FmodChangesView *fmodView();

    app::AppSettings *m_settings;
    const platform::IPlatform *m_platform = nullptr;
    std::function<void(const QString &)> m_edit; ///< opens the built-in editor; empty when not offered
    std::function<QString()> m_root;
    QString m_path;
    Storage m_storage = Storage::Unknown;
    core::FileDiff m_diff;
    bool m_hasDiff = false;
    bool m_canRender = false;
    bool m_rendered = false;
    int m_loading = 0;              ///< counts loads, so a late spinner never covers a newer file

    QWidget *m_header;
    QLabel *m_name;
    QLabel *m_stateIcon;
    QLabel *m_where;
    ZoomControls *m_zoom;          ///< + − Fit and the percent, lent to the image or 3D view on screen
    IconButton *m_moreButton;
    IconButton *m_popOutButton;
    IconButton *m_closeButton;

    QSplitter *m_split;
    QWidget *m_toolbar;             ///< the Rendered / Changes pair
    QToolButton *m_renderedButton;
    QToolButton *m_sourceButton;
    QTextBrowser *m_renderedView;
    QLabel *m_caption;
    QStackedWidget *m_stack;
    QWidget *m_messagePage;
    QLabel *m_messageIcon;
    Skeleton *m_skeleton;          ///< the shape of a preview while it loads
    QLabel *m_messageTitle;
    QLabel *m_messageDetails;
    const core::RepositoryState *m_notesSource = nullptr;
    QWidget *m_notesSection;         ///< the heading and the notes about the open file
    QVBoxLayout *m_notesList;        ///< those notes, one card each, as everywhere else
    QWidget *m_leaveNoteRow;         ///< "Leave a note on this file  [Leave note]"
    PillButton *m_leaveNote;         ///< opens the note box; reads "Edit note (draft)" while a draft waits
    QWidget *m_noteBox;              ///< the note being written about the open file
    QLineEdit *m_noteText;
    PillButton *m_notePost;
    FileRefCompleter *m_noteRefs;
    std::function<core::Snapshot()> m_noteTarget;
    std::function<QList<core::Note>(const QString &path)> m_notesFor;
    bool m_holdsNotes = false;
    std::optional<core::Note> m_editingHeld; ///< the waiting note the note box is changing, if any
    QLabel *m_notesHeading;          ///< "NOTES", or "NOTES FOR YOUR NEXT SAVE" while holding notes
    QLabel *m_leaveNoteLabel;
    bool m_noteOpen = false;
    QWidget *m_folderGrid;           ///< a folder's biggest pictures, under its name (docs/ui/06 §8)
    QList<QLabel *> m_folderTiles;   ///< the grid's cells, in reading order
    QStringList m_folderPictures;    ///< absolute paths the tiles show, parallel to the first tiles
    TextDiffView *m_text;
    ImageCompareView *m_images;
    BinaryCard *m_card;
    VideoCompareView *m_video = nullptr;
    AudioCompareView *m_audio = nullptr;
    MidiRollView *m_midi = nullptr;
    ModelCompareView *m_model = nullptr;
    ShaderGraphView *m_shaderGraph = nullptr;
    FmodChangesView *m_fmod = nullptr;
    bool m_fmodWaiting = false;
    QString m_fmodFolder;           ///< the Metadata folder showFmodProject was given
    QString m_fmodEvents;           ///< the FMOD events that play the current file, one a line, or the bank it builds
    QString m_fmodInside;           ///< what changed inside a built bank, one line each
    FmodLoader m_fmodLoader;
    QString m_fmodLabel;            ///< "Played by" or "Built from", for m_fmodEvents
    QString m_fmodEventsPath;       ///< the file m_fmodEvents is about     ///< the FMOD list being compared is still the one to show

    core::IGitBackend *m_backend = nullptr;
    core::IGitBackend *m_pictureSource = nullptr;
    core::FileDiff m_screenDiff;    ///< what the screen asked to show, for going back to "Now"
    QList<core::FileVersion> m_history;
    QString m_historyPath;          ///< the file m_history belongs to
    int m_versionRequest = 0;       ///< counts version loads, so a late answer never covers a newer one
    QHash<QString, QString> m_versionFiles; ///< snapshot id -> its version written out for a thumbnail
    QWidget *m_versions;
    QLabel *m_versionStatusIcon;
    QLabel *m_versionStatus;
    QComboBox *m_versionPicker;
    QWidget *m_versionActions;
    PillButton *m_bringBackVersion;
    PillButton *m_bringBackCopy;

    QScrollArea *m_lower;           ///< versions and details, below the split
    QGridLayout *m_details;
    QList<QLabel *> m_detailValues; ///< Size, Kind, Dimensions, Stored, Id, in grid order
    IconButton *m_copyId = nullptr; ///< copies the Id row's value; shown with it
    QList<QLabel *> m_detailLabels;
    QVBoxLayout *m_extraSlot;
    QPointer<QWidget> m_extra;
    QTimer *m_spinnerDelay;
    QString m_cardPicturePath;      ///< the file whose thumbnail the card is waiting for
    bool m_splitMoved = false;      ///< the person dragged the split, so fitLower() leaves it alone
};

} // namespace gitease::ui
