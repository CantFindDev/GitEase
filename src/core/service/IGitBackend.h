#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/BringBack.h"
#include "core/model/BringIn.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/FileDiff.h"
#include "core/model/FileLock.h"
#include "core/model/FolderInspection.h"
#include "core/model/Identity.h"
#include "core/model/LargeFileSetup.h"
#include "core/model/ProjectFiles.h"
#include "core/model/Snapshot.h"
#include "core/model/Timeline.h"
#include "core/notes/Notes.h"
#include "core/process/GitCommand.h"

#include <QObject>

#include <functional>

namespace gitease::core {

class GitOperation;
class OperationQueue;
class RepositoryState;

// The asynchronous, plain-language repository API the UI talks to.
// Every method returns immediately; the returned operation reports progress and completion.
// Returned operations are valid until the event loop runs after their finished() signal.
// Result callbacks run before finished() and only when the operation succeeds.
class IGitBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual RepositoryState *state() const = 0;
    virtual OperationQueue *queue() const = 0;

    // ---- Projects ----

    // Works out whether `folder` is a project GitEase can open. Doesn't need an open repository.
    virtual GitOperation *inspectFolder(const QString &folder,
                                        std::function<void(const FolderInspection &)> onResult) = 0;

    // Starts tracking a folder that isn't a repository yet.
    virtual GitOperation *createRepository(const QString &folder) = 0;

    // Makes `root` the current repository and loads its status.
    virtual GitOperation *openRepository(const QString &root) = 0;

    virtual void closeRepository() = 0;

    // Reloads changed files and version info. Repeated calls while one is waiting are merged.
    virtual GitOperation *refreshStatus() = 0;

    // ---- Changed files ----

    // What to preview for one changed file. A newer request replaces one that hasn't started.
    // `requester` is the screen asking: a newer preview replaces only a waiting preview from the
    // same screen, so one panel moving on never throws away another panel's preview.
    virtual GitOperation *loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult,
                                   const QObject *requester = nullptr) = 0;

    // Saves exactly `files` as a new snapshot. Fails with IdentityMissing if no name/email is set.
    /// `note`, when not empty, is saved in the same snapshot as a note about it (docs/06), tagging
    /// `noteMentions` (userIds, or kEveryoneMention).
    virtual GitOperation *saveSnapshot(const QString &message, const QList<FileChange> &files,
                                       const QString &note = {}, const QStringList &noteMentions = {}) = 0;

    // Puts `files` back to how they were in the last snapshot, after making a safety backup.
    // `onBackup` receives the backup's ref (e.g. for an Undo button).
    virtual GitOperation *discardChanges(const QList<FileChange> &files,
                                         std::function<void(const QString &backupRef)> onBackup = {}) = 0;

    // Makes Git record renames that only changed capital letters.
    virtual GitOperation *includeCaseRenames(const QList<CaseMismatch> &renames) = 0;

    // ---- Timeline ----

    // Snapshots arranged into version lanes. `allVersions` = every version side by side; otherwise
    // the history of the current version as one line (buildVersionHistory). Empty before the first snapshot.
    virtual GitOperation *loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult) = 0;

    // The files a snapshot changed compared with the snapshot before it.
    virtual GitOperation *loadSnapshotFiles(const Snapshot &snapshot,
                                            std::function<void(const QList<FileChange> &)> onResult) = 0;

    // What `file` looked like before and after `snapshot`. A newer request replaces one that hasn't started.
    // `requester` is the screen asking: a newer preview replaces only a waiting preview from the
    // same screen, so one panel moving on never throws away another panel's preview.
    virtual GitOperation *loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult,
                                           const QObject *requester = nullptr) = 0;

    // Puts `path` back to how it was in `snapshot` and saves that as a new snapshot.
    // History is never rewritten; the current files are backed up first. `pathInSnapshot` is the
    // file's name in `snapshot` when it has been renamed since; empty means `path`.
    virtual GitOperation *restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path,
                                                  const QString &pathInSnapshot = {}) = 0;

    /// Every snapshot that changed `path`, newest first, at most `limit` of them, following it through
    /// renames: each carries the name the file had in that snapshot. Read-only.
    virtual GitOperation *loadFileHistory(const QString &path, std::function<void(const QList<FileVersion> &)> onResult,
                                          int limit = 200) = 0;

    /// Writes `pathInSnapshot` as it was in `snapshot` to a temporary file (core/fs/PreviewFiles)
    /// for a thumbnail, and hands `onResult` its path; empty when it is over 64 MB, missing, or a
    /// big file that was never downloaded (nothing is downloaded for a picture). Read-only.
    virtual GitOperation *extractFileVersion(const Snapshot &snapshot, const QString &pathInSnapshot,
                                             std::function<void(const QString &file)> onResult) = 0;

    /// `file` as it was in `snapshot` against the project folder now. A newer request from the same
    /// `requester` replaces a waiting one.
    virtual GitOperation *loadFileVersionDiff(const Snapshot &snapshot, const FileChange &file,
                                              std::function<void(const FileDiff &)> onResult,
                                              const QObject *requester = nullptr) = 0;

    /// Writes `path` as it was in `snapshot` beside it under a new name (core::copyNameFor), never
    /// touching the original; `onResult` gets the new repository-relative path. `pathInSnapshot` is
    /// the file's name in `snapshot` when it has been renamed since; empty means `path`.
    virtual GitOperation *restoreFileAsCopy(const Snapshot &snapshot, const QString &path,
                                            std::function<void(const QString &copyPath)> onResult = {},
                                            const QString &pathInSnapshot = {}) = 0;

    // ---- Versions ----
    // Unsaved work is never lost: switching away puts it aside automatically, and switching back
    // brings it back automatically when nothing else changed in between.

    virtual GitOperation *loadVersions(std::function<void(const QList<VersionInfo> &)> onResult) = 0;

    // Starts a new version from the current snapshot (unsaved work comes along) or from an older
    // snapshot (unsaved work is put aside). Also used for "Keep working from here" while visiting.
    virtual GitOperation *createVersion(const QString &name, const QString &fromSnapshotId = {}) = 0;
    virtual GitOperation *switchVersion(const QString &name) = 0;
    virtual GitOperation *renameVersion(const QString &name, const QString &newName) = 0;
    // Only versions whose snapshots are all part of another version can be deleted.
    virtual GitOperation *deleteVersion(const QString &name) = 0;

    // ---- Visiting old snapshots ----

    // Makes the project folder look like `snapshot` for a while. Unsaved work is put aside.
    virtual GitOperation *visitSnapshot(const Snapshot &snapshot) = 0;
    // Goes back to the version the visit started from and brings its unsaved work back.
    virtual GitOperation *returnToLatest() = 0;

    // ---- Bringing another version in ----

    virtual GitOperation *previewBringIn(const QString &version,
                                         std::function<void(const BringInPreview &)> onResult) = 0;
    // Moves the current version ahead when possible (no extra snapshot); otherwise makes one
    // "brought in" snapshot. Files both sides changed wait for decisions (status().needsDecisions()).
    virtual GitOperation *bringInVersion(const QString &version) = 0;

    // ---- Files two sides changed ----

    virtual GitOperation *resolveConflict(const QString &path, ConflictChoice choice) = 0;
    // Both sides of the file (already the right way round while syncing), for combining line by line.
    virtual GitOperation *loadConflict(const QString &path, std::function<void(const ConflictFile &)> onResult) = 0;
    // Saves the file the user combined as the decision for `path`.
    virtual GitOperation *resolveConflictWithContent(const QString &path, const QByteArray &content) = 0;
    // Completes bringing in (or bringing back) once every file is decided.
    virtual GitOperation *finishDecisions() = 0;
    // Puts everything back the way it was before bringing in (or bringing back) started.
    virtual GitOperation *cancelDecisions() = 0;

    // ---- Put aside & backups ----

    // Moves all unsaved changes out of the project folder so they can be brought back later.
    virtual GitOperation *putAside(std::function<void(const QString &ref)> onPutAside = {}) = 0;
    /// Lists a kept entry's files and those of them that are also changed, unsaved, in the folder.
    virtual GitOperation *checkBringBack(const PutAsideEntry &entry,
                                         std::function<void(const QList<FileChange> &files, const QStringList &clashes)> onResult) = 0;
    /// Brings the requested files of kept work back into the folder, leaving unsaved work where it is.
    /// Refused while a requested file clashes with unsaved work and has no choice in `request`.
    virtual GitOperation *bringBack(const PutAsideEntry &entry, const BringBackRequest &request = {},
                                    std::function<void(const BringBackResult &)> onResult = {}) = 0;
    /// Puts what `result` brought back into its entry again and restores what was replaced. Refused
    /// when the entry or any of the touched files changed since, so nothing edited later is lost.
    virtual GitOperation *undoBringBack(const BringBackResult &result) = 0;
    virtual GitOperation *forgetPutAside(const PutAsideEntry &entry) = 0;
    virtual GitOperation *loadPutAsideFiles(const PutAsideEntry &entry,
                                            std::function<void(const QList<FileChange> &)> onResult) = 0;
    // `requester` is the screen asking: a newer preview replaces only a waiting preview from the
    // same screen, so one panel moving on never throws away another panel's preview.
    virtual GitOperation *loadPutAsideDiff(const PutAsideEntry &entry, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult,
                                           const QObject *requester = nullptr) = 0;

    // ---- Online ----

    // Downloads the project at `url` into `folder` (which must not exist yet or be empty). Doesn't open it.
    virtual GitOperation *cloneProject(const QString &url, const QString &folder) = 0;
    // Connects the open project to a new, empty online copy at `url` and uploads the current version.
    virtual GitOperation *publishProject(const QString &url) = 0;
    // Quietly looks for new snapshots online (updates the "N new changes" counts). Changes no files.
    virtual GitOperation *checkOnline() = 0;
    // Gets new snapshots from the online copy, puts yours after them (replay; merge only when your
    // unpublished snapshots brought versions together) and uploads. Never overwrites anyone.
    // Files both sides changed wait for decisions; finishDecisions() then continues the sync.
    virtual GitOperation *sync() = 0;

    // ---- Big files (photos, videos, 3D scenes) ----

    // Which kinds of big file this project already stores separately, and whether this computer
    // can do it at all (Git LFS installed).
    virtual GitOperation *loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult) = 0;

    // Stores `patterns` separately from now on (and stops doing it for `stopTracking`), then saves
    // the change as its own snapshot so everyone working on the project gets the same setup.
    virtual GitOperation *setLargeFileTypes(const QStringList &patterns,
                                            const QStringList &stopTracking = {}) = 0;

    // The rescue when the online service refuses a file for being too big: stores `add` separately
    // from now on and converts every file matching `convert` that already sits inside snapshots
    // nobody has uploaded yet. Snapshots that are already online are never touched.
    virtual GitOperation *storeBigFilesSeparately(const QStringList &add, const QStringList &convert) = 0;

    // ---- Files reserved so two people can't paint over each other ----

    // Asks the online copy who has reserved what. Quiet: a failure only clears the list.
    virtual GitOperation *refreshLocks() = 0;
    // Reserves `path` for this person, or gives it back. Only their own reservation can be given back.
    virtual GitOperation *lockFile(const QString &path) = 0;
    virtual GitOperation *unlockFile(const QString &path) = 0;

    // The name the online service knows the person by, so GitEase can tell their own
    // reservations from other people's. Empty while signed out.
    virtual void setOnlineAccount(const QString &login) = 0;

    // ---- Notes on snapshots (docs/06) ----

    /// Reads every note file in the current snapshot. Nothing to read is an empty result, not a failure.
    virtual GitOperation *loadNotes(std::function<void(const NoteSources &)> onResult) = 0;
    /// Writes a note about `target` (and `file` in it, when not empty) and saves only that note as a
    /// snapshot of its own, which the timeline shows under `target` instead of as a row.
    virtual GitOperation *addNote(const Snapshot &target, const QString &file, const QString &text,
                                  const QStringList &mentions = {}) = 0;
    /// Writes a note about `file` that waits on disk, unsaved, and goes with the next snapshot that
    /// saves `file`; it then belongs to that snapshot's version of the file (docs/06).
    virtual GitOperation *holdFileNote(const QString &file, const QString &text, const QStringList &mentions = {}) = 0;
    /// Gives a waiting note (holdFileNote) new words, or with none removes it; nothing is saved, as
    /// the note never was. Refused for a note that is no longer waiting.
    virtual GitOperation *changeHeldNote(const Note &note, const std::optional<QString> &text) = 0;
    /// Gives the user's own `note` new words, saved as a small snapshot of its own; the old words
    /// stay in the history. Refused for somebody else's note.
    virtual GitOperation *editNote(const Note &note, const QString &text, const QStringList &mentions = {}) = 0;
    /// Empties the user's own `note` and marks it deleted (a file whose notes are all deleted goes),
    /// saved as a small snapshot of its own. Refused for somebody else's note.
    virtual GitOperation *deleteNote(const Note &note) = 0;

    // ---- The whole project (File tree) ----

    /// Lists every file of the project on `side`. Note files are left out, as everywhere.
    virtual GitOperation *loadProjectFiles(ProjectSide side, std::function<void(const ProjectFiles &)> onResult) = 0;
    /// What differs between the project folder and the online copy of this version: New = only on
    /// this computer, Deleted = only online, Modified = different. Empty when nothing is online.
    virtual GitOperation *loadOnlineDifferences(std::function<void(const QList<FileChange> &)> onResult) = 0;
    /// Previews `file` as `side` has it, or, with `compare`, the online copy against this computer's.
    /// `requester` is the screen asking: a newer preview replaces only its own waiting one.
    virtual GitOperation *loadProjectFilePreview(const FileChange &file, ProjectSide side, bool compare,
                                                 std::function<void(const FileDiff &)> onResult,
                                                 const QObject *requester = nullptr) = 0;

    // ---- Git console (Help tab) ----

    // Runs `git <arguments>` in the open project, exactly as typed. Unless `lookOnly`, a safety backup of
    // the files is taken first (`onBackup` gets its ref) and the status is refreshed afterwards.
    // `onResult` always receives git's answer; the operation only fails if it couldn't run at all.
    virtual GitOperation *runConsoleCommand(const QStringList &arguments, bool lookOnly,
                                            std::function<void(const GitResult &)> onResult,
                                            std::function<void(const QString &backupRef)> onBackup = {}) = 0;

    // ---- Identity ----

    virtual GitOperation *readIdentity(std::function<void(const Identity &)> onResult) = 0;
    virtual GitOperation *saveIdentity(const Identity &identity, bool forAllProjects) = 0;
};

} // namespace gitease::core
