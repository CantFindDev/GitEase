#pragma once

#include "core/actions/Action.h"
#include "core/local/ProjectConfig.h"
#include "core/fs/CaseMismatchScanner.h"
#include "core/lfs/BigFilesAhead.h"
#include "core/lfs/BigFileStore.h"
#include "core/lfs/IgnoreList.h"
#include "core/model/BringBack.h"
#include "core/model/BringIn.h"
#include "core/model/PutAsideEntry.h"
#include "core/safety/BackupRetention.h"
#include "core/model/FileDiff.h"
#include "core/model/FileLock.h"
#include "core/model/FolderInspection.h"
#include "core/model/Identity.h"
#include "core/model/LargeFileSetup.h"
#include "core/model/ProjectFiles.h"
#include "core/model/Presence.h"
#include "core/model/Servers.h"
#include "core/model/Snapshot.h"
#include "core/model/SnapshotTags.h"
#include "core/model/Timeline.h"
#include "core/notes/Notes.h"
#include "core/preview/FmodProject.h"
#include "core/process/GitCommand.h"
#include "core/tutorial/PracticeProject.h"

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

signals:
    /// A command that can change the project is about to run for the action described by `action`;
    /// the Git console echoes it when asked to (docs/01, "Show me the commands I'm running").
    void commandRunning(const QString &action, const gitease::core::GitCommand &command);

public:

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
    /// `noteMentions` (userIds, or kEveryoneMention). `tags` (tag ids) go on the new snapshot.
    virtual GitOperation *saveSnapshot(const QString &message, const QList<FileChange> &files,
                                       const QString &note = {}, const QStringList &noteMentions = {},
                                       const QStringList &tags = {}) = 0;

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

    /// Every snapshot of every version, here and in the online copy, for the Activity section: who
    /// saved what and when, newest first. Snapshots that only bring a version in and note snapshots
    /// are left out. Empty before the first snapshot. Read-only.
    virtual GitOperation *loadActivity(std::function<void(const QList<Snapshot> &)> onResult) = 0;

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
    /// Puts every one of `paths` back to how it was in `snapshot`, as one new snapshot after one
    /// backup; each file keeps the name it has in `snapshot`.
    virtual GitOperation *restoreFilesFromSnapshot(const Snapshot &snapshot, const QStringList &paths) = 0;

    /// Every snapshot that changed `path`, newest first, at most `limit` of them, following it through
    /// renames: each carries the name the file had in that snapshot. Read-only.
    virtual GitOperation *loadFileHistory(const QString &path, std::function<void(const QList<FileVersion> &)> onResult,
                                          int limit = 200) = 0;

    /// Like extractFileVersion for any blob `object` (an id, or "<snapshot>:<path>"); `suffix` is
    /// the file ending the copy gets, so readers recognise it.
    virtual GitOperation *extractObject(const QString &object, const QString &suffix,
                                        std::function<void(const QString &file)> onResult) = 0;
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
    // ---- Servers (docs/14): one project on several servers, each its own team ----

    /// The project's servers, origin first, the one this computer syncs with marked.
    virtual GitOperation *loadServers(std::function<void(const QList<ServerInfo> &)> onResult) = 0;
    /// Adds the server at `url` called `label` (empty: from the address); `onAdded` gets its remote.
    virtual GitOperation *addServer(const QString &url, const QString &label,
                                    std::function<void(const QString &remote)> onAdded = {}) = 0;
    /// Renames a server as people see it (this computer only); empty goes back to the address's name.
    virtual GitOperation *setServerLabel(const QString &remote, const QString &label) = 0;
    /// Marks `remote` as a copy only (a backup Sync sends to and never takes from), or a team again.
    virtual GitOperation *setServerCopyOnly(const QString &remote, bool copyOnly) = 0;
    /// Syncs with `remote` from now on: its versions show, the same version opens when it has one
    /// (else its main one), and a server with nothing yet starts from the version in front. Refused
    /// with unsaved work (guard_saveBeforeSwitchingServer) or while visiting or deciding.
    virtual GitOperation *switchServer(const QString &remote) = 0;
    /// Forgets `remote` on this computer (never deletes anything online). Refused for the server in
    /// use, the first one, and while a copy has snapshots that server hasn't got.
    virtual GitOperation *removeServer(const QString &remote) = 0;

    /// Renames `name` to `newName`; a version that is online is renamed there too, for everyone
    /// (docs/14): refused until this copy matches the online one, and for the online main version
    /// (guard_renameMainOnline), which only the host can rename. Teammates' copies follow on their
    /// next check or Sync.
    virtual GitOperation *renameVersion(const QString &name, const QString &newName) = 0;
    // Only versions whose snapshots are all part of another version can be deleted.
    virtual GitOperation *deleteVersion(const QString &name) = 0;

    // ---- Visiting old snapshots ----

    // Makes the project folder look like `snapshot` for a while. Unsaved work is put aside.
    virtual GitOperation *visitSnapshot(const Snapshot &snapshot) = 0;
    // Goes back to the version the visit started from and brings its unsaved work back.
    virtual GitOperation *returnToLatest() = 0;
    /// Gives `snapshot`, which only this computer has, the new `message` (docs/03, Case A): it and
    /// every later snapshot of the version are made again with the same files, after a safety
    /// pointer. `onDone` gets the version's tip before and after, for Undo.
    virtual GitOperation *fixSnapshotWording(const Snapshot &snapshot, const QString &message,
                                             std::function<void(const QString &before, const QString &after)> onDone = {}) = 0;
    /// Saves a new snapshot that takes `snapshot`'s changes back out, never changing it (docs/05: the
    /// Undo for what is already online). Unsaved work is put aside and comes back after.
    virtual GitOperation *reverseSnapshot(const Snapshot &snapshot) = 0;
    /// Makes `snapshot` the latest one of the version being worked on (while visiting: the version
    /// the visit started from), on this computer only (docs/05). Refused when a later snapshot is on
    /// any server. Unsaved work is put aside and stays there; a pointer keeps the old tip under
    /// `refs/gitease/before-rewind/`. `onDone` gets the version's tip before and after, for Undo.
    virtual GitOperation *rewindVersion(const Snapshot &snapshot,
                                        std::function<void(const QString &before, const QString &after)> onDone = {}) = 0;
    /// Makes `snapshot` the latest one of the version being worked on for everyone (docs/05, Advanced
    /// mode): under the history lock, with a rewrite record other computers follow, uploaded with
    /// --force-with-lease. Refused until this copy matches the online one. `onDone` as rewindVersion.
    virtual GitOperation *rewindOnlineVersion(const Snapshot &snapshot, const QString &reason,
                                              std::function<void(const QString &before, const QString &after)> onDone = {}) = 0;
    /// Puts `version` back on `originalTip` if it still ends on `rewoundTo`, and brings back the
    /// work the rewind put aside.
    virtual GitOperation *undoRewind(const QString &version, const QString &rewoundTo, const QString &originalTip) = 0;
    /// Renames `snapshot`, which is already online, for everyone (docs/03, Case B; Advanced mode with
    /// destructive actions): under the history lock, with a rewrite record other computers repair from.
    virtual GitOperation *fixOnlineSnapshotWording(const Snapshot &snapshot, const QString &message, const QString &reason) = 0;
    /// Puts `version` back on `originalTip` if it still points at `rewrittenTip`.
    virtual GitOperation *undoFixWording(const QString &version, const QString &rewrittenTip, const QString &originalTip) = 0;

    // ---- Bringing another version in ----

    virtual GitOperation *previewBringIn(const QString &version,
                                         std::function<void(const BringInPreview &)> onResult) = 0;
    // Moves the current version ahead when possible (no extra snapshot); otherwise makes one
    // "brought in" snapshot. Files both sides changed wait for decisions (status().needsDecisions()).
    virtual GitOperation *bringInVersion(const QString &version) = 0;
    /// Lines `versions` up with the current one (docs/03): brings everything each of them has into the
    /// current version, then moves them all to that snapshot and, with `upload` on an online project,
    /// uploads them together (never forced). Files both sides changed wait for decisions; Finish
    /// carries on with the rest (status().lineUpPending).
    virtual GitOperation *lineUpVersions(const QStringList &versions, bool upload) = 0;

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
    /// Puts only the unsaved changes of `paths` aside, as one put-aside entry; the rest stay.
    virtual GitOperation *putAsideFiles(const QStringList &paths) = 0;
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
    /// Forgets every safety copy of the project; work that was put aside stays.
    virtual GitOperation *forgetAllBackups() = 0;
    /// How many safety copies the project keeps and the space they hold.
    virtual GitOperation *loadBackupUsage(std::function<void(const BackupUsage &)> onResult) = 0;
    /// The limits safety copies are tidied to after each new one; a change tidies the open project at once.
    virtual void setBackupLimits(const BackupLimits &limits) = 0;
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

    // ---- The tutorial's practice project (docs/07, Tutorial) ----

    /// Builds `project`'s made-up history into a new online copy at `onlineFolder` (replacing one GitEase
    /// made before, never anything else) and downloads it into `folder`, which must be empty or not exist.
    /// `practice` marks it as the tutorial's practice project, which goes once closed; a sample project
    /// (false) is the person's to keep. Doesn't open it.
    virtual GitOperation *makePracticeProject(const PracticeProject &project, const QString &folder,
                                              const QString &onlineFolder, bool practice) = 0;
    /// The pretend teammate saves `change` on main in the online copy at `onlineFolder`. Changes nothing here.
    virtual GitOperation *saveAsPracticeTeammate(const PracticeProject &project, const PracticeChange &change,
                                                 const QString &onlineFolder) = 0;
    /// "Change it for me": writes `change` into the open project's folder, only when it is a practice project.
    virtual GitOperation *changePracticeFile(const PracticeChange &change) = 0;
    // Connects the open project to a new, empty online copy at `url` and uploads the current version.
    virtual GitOperation *publishProject(const QString &url) = 0;
    // Quietly looks for new snapshots online (updates the "N new changes" counts). Changes no files.
    virtual GitOperation *checkOnline() = 0;
    /// Downloads the big files of the online copy's newest snapshot of the current version before
    /// Sync needs them (docs/17 TA-1): quietly, at low priority, each at most `maxFileBytes`
    /// (0 = no limit), beside the other operations, and stopped as soon as one of them starts
    /// changing the project. `onStart` hears what it gets and whose snapshots they are, before the
    /// download begins; with nothing to get it finishes without calling it. Changes no files.
    virtual GitOperation *downloadBigFilesAhead(qint64 maxFileBytes,
                                                std::function<void(const AheadPlan &, const QStringList &people)> onStart) = 0;
    /// True while a download ahead is running or waiting to.
    virtual bool isDownloadingAhead() const = 0;
    /// How much room the project's big files take and how much clearing those older than `keepDays`
    /// days would give back (docs/17 TA-2). Measures only: asks no server, removes nothing.
    virtual GitOperation *loadBigFileSpace(int keepDays, std::function<void(const BigFileSpace &)> onResult) = 0;
    /// Removes the big files of snapshots older than `keepDays` days that the server confirms it has,
    /// never one that put-aside work, a backup, an unsent snapshot or the saving list uses. With
    /// `onlyWhenDue` it runs only once every BigFileStore::kEveryDays days and is quiet (background).
    virtual GitOperation *clearOldBigFiles(int keepDays, bool onlyWhenDue,
                                           std::function<void(const BigFileSpace &)> onResult = {}) = 0;
    // Gets new snapshots from the online copy, puts yours after them (replay; merge only when your
    // unpublished snapshots brought versions together) and uploads. Never overwrites anyone.
    // Files both sides changed wait for decisions; finishDecisions() then continues the sync.
    virtual GitOperation *sync() = 0;
    /// Makes the online copy of the version being worked on follow this computer's (Advanced mode,
    /// docs/03): with `keepOnlineSnapshots` the snapshots only the online copy has are made again
    /// after this computer's ("Sync, mine first"), without they leave the version ("Replace the
    /// online version"). Under the history lock, with a rewrite record, --force-with-lease, and the
    /// online tip kept under `refs/gitease/before-overwrite/`. Refused when the online copy has
    /// nothing this computer lacks.
    virtual GitOperation *overwriteOnlineVersion(bool keepOnlineSnapshots, const QString &reason) = 0;
    /// The version being worked on was removed online: forgets that it was online and syncs, which
    /// uploads it again (docs/03, orphaned copies).
    virtual GitOperation *uploadVersionAgain() = 0;
    /// The versions whose copy here is exactly their online version (nothing of the person's own in it),
    /// which can be forgotten safely; the current one is never among them.
    virtual GitOperation *loadTidyCandidates(std::function<void(const QStringList &)> onResult) = 0;
    /// Forgets the copies of `versions` that are still exactly their online version; others stay.
    virtual GitOperation *forgetCopies(const QStringList &versions) = 0;

    // ---- Big files (photos, videos, 3D scenes) ----

    // Which kinds of big file this project already stores separately, and whether this computer
    // can do it at all (Git LFS installed).
    virtual GitOperation *loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult) = 0;

    // Stores `patterns` separately from now on (and stops doing it for `stopTracking`), then saves
    // the change as its own snapshot so everyone working on the project gets the same setup.
    virtual GitOperation *setLargeFileTypes(const QStringList &patterns,
                                            const QStringList &stopTracking = {}) = 0;

    // Replaces the project's top .gitattributes with `contents`, saved as its own snapshot (Advanced
    // mode's "Edit the file as text" on the Big files page).
    virtual GitOperation *saveLargeFileList(const QByteArray &contents) = 0;

    // The rescue when the online service refuses a file for being too big: stores `add` separately
    // from now on and converts every file matching `convert` that already sits inside snapshots
    // nobody has uploaded yet. Snapshots that are already online are never touched.
    virtual GitOperation *storeBigFilesSeparately(const QStringList &add, const QStringList &convert) = 0;

    // ---- Leaving files out (.gitignore) ----

    /// What leaving out `line` would touch: the saved files it matches and how many new files it hides.
    virtual GitOperation *previewIgnore(const QString &line, std::function<void(const IgnorePreview &)> onResult) = 0;
    /// Writes `line` into GitEase's section of .gitignore and saves that as its own snapshot. With
    /// `stopKeeping`, saved files the line matches leave the snapshots from then on but stay on disk.
    virtual GitOperation *ignorePath(const QString &line, bool stopKeeping) = 0;
    /// Leaves out what the kind of project `templateId` makes by itself (IgnoreTemplates), the
    /// lines .gitignore lacks only, saved as its own snapshot. Saved files stay kept.
    virtual GitOperation *applyIgnoreTemplate(const QString &templateId) = 0;
    /// Takes `lines` back out of GitEase's section of .gitignore, saved as a snapshot of its own.
    /// Lines written by hand or by other tools are never touched.
    virtual GitOperation *stopLeavingOut(const QStringList &lines) = 0;
    /// Everything the project's lists leave out right now that isn't saved in a snapshot, with the
    /// rule that does it. A folder left out whole is one entry ending in '/', not every file inside.
    virtual GitOperation *loadLeftOut(std::function<void(const QList<LeftOutMatch> &)> onResult) = 0;
    /// Brings back just `path` by writing an exception for it into GitEase's section of .gitignore,
    /// saved as its own snapshot; the rule that left it out stays. Refused, with the list as it was,
    /// when the path would still be left out afterwards (a later rule, or a folder's own list).
    virtual GitOperation *stopLeavingOutPath(const QString &path, bool isFolder) = 0;
    /// Takes line `line` (reading `pattern`) out of the project list `listPath`, wherever in the file
    /// it is, saved as its own snapshot. Refused when the line no longer reads `pattern`.
    virtual GitOperation *removeLeaveOutRule(const QString &listPath, int line, const QString &pattern) = 0;
    /// Replaces the project's top .gitignore with `contents`, saved as its own snapshot (Advanced
    /// mode's "Edit as text").
    virtual GitOperation *saveLeaveOutList(const QByteArray &contents) = 0;
    /// Saves the project's conventions and tags in .gitease/config.json as a snapshot of its own, so
    /// everyone gets them with Sync; a list left out stays as it is. Makes the conventions known at once.
    virtual GitOperation *saveTagLists(const std::optional<QList<SnapshotTag>> &conventions,
                                       const std::optional<QList<TagDefinition>> &tags) = 0;
    /// Gives version `name` the version colour `index` for everyone (negative: chosen from its name
    /// again), saved in .gitease/config.json as a snapshot of its own.
    virtual GitOperation *saveVersionColor(const QString &name, int index) = 0;
    /// Gives the project the name, icon and colour in `look` for everyone, saved in
    /// .gitease/config.json as a snapshot of its own. With the picture icon, `picturePng` (when not
    /// empty) becomes the project's picture; any other icon removes the picture.
    virtual GitOperation *saveProjectLook(const ProjectConfig::ProjectLook &look, const QByteArray &picturePng = {}) = 0;
    /// Makes `path` (relative to the root; "" for the project folder) the file "Open in…" opens for
    /// everyone, or goes back to the one found for nullopt; kept in the shared settings, no snapshot.
    virtual GitOperation *saveMainFile(const std::optional<QString> &path) = 0;
    /// Sets how files are reserved by themselves when changed (docs/17 TA-3), for everyone; kept in
    /// the shared settings, no snapshot.
    virtual GitOperation *saveAutoReserve(const ProjectConfig::AutoReserve &settings) = 0;
    /// Sets how files changed in other versions are warned about (docs/17 TA-5), for everyone; kept
    /// in the shared settings, no snapshot.
    virtual GitOperation *saveOtherVersions(const ProjectConfig::OtherVersions &settings) = 0;

    // ---- Presence (docs/08) ----

    /// Tells the team this person's status, profile picture (`picture`, PNG, empty for none) and sound
    /// tag (the file `soundFile`, empty for none) through the online copy, a tiny record of their own;
    /// Invisible and Offline take it away. Quiet: never fails, kept out of the action log.
    virtual GitOperation *publishPresence(PresenceStatus status, const QByteArray &picture, const QString &soundFile = {}) = 0;

    // ---- Files reserved so two people can't paint over each other ----

    // Asks the online copy who has reserved what. Quiet: a failure only clears the list.
    virtual GitOperation *refreshLocks() = 0;
    // Reserves `path` for this person, or gives it back. Only their own reservation can be given back.
    virtual GitOperation *lockFile(const QString &path) = 0;
    virtual GitOperation *unlockFile(const QString &path) = 0;
    /// Reserves, quietly, the changed files the project's settings say to reserve by themselves
    /// (docs/17 TA-3): of a big-file kind, nobody holds them yet, and not tried before while they
    /// stayed changed. Remembers them as GitEase's own in localFolder()/autoreserved.json.
    /// Background; finishes at once when there is nothing to reserve.
    virtual GitOperation *reserveChangedFiles() = 0;
    /// Gives back every file GitEase reserved by itself that has no unsaved change left (after Sync
    /// uploaded). Files reserved by hand stay reserved. Never forced. Background.
    virtual GitOperation *giveBackAutoReserved() = 0;
    /// Looks through the other versions, on this computer and online, for files changed in them
    /// lately since they parted from the current one (docs/17 TA-5), into
    /// RepositoryState::otherVersionChanges(). Read-only and background; finishes at once when no
    /// version moved since the last look.
    virtual GitOperation *findOtherVersionChanges() = 0;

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
    /// Shows `title` instead of `target`'s own title from now on, for everyone, without changing
    /// any snapshot (docs/03, Case C): a correction note saved as a snapshot of its own.
    virtual GitOperation *correctSnapshotTitle(const Snapshot &target, const QString &title) = 0;
    /// Gives `target` exactly the tags `ids` (none clears them), saved as a hidden note snapshot so
    /// the change reaches everyone with Sync and can be made again at any time.
    virtual GitOperation *setSnapshotTags(const Snapshot &target, const QStringList &ids) = 0;
    /// Saves `sourceFile` as this person's producer tag in .gitease/tags/ (docs/08), replacing the
    /// one they had, as a snapshot of its own; an empty `sourceFile` removes their tag.
    virtual GitOperation *saveProducerTag(const QString &sourceFile) = 0;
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
    /// Both sides of the FMOD Studio project whose Metadata folder is `metadataFolder` (docs/16):
    /// `snapshot` against its first parent, or, for a snapshot with no id, the project folder against
    /// the latest snapshot. `requester` is the screen asking: a newer request replaces its waiting one.
    virtual GitOperation *loadFmodChanges(const QString &metadataFolder, const Snapshot &snapshot,
                                          std::function<void(const FmodFiles &)> onResult,
                                          const QObject *requester = nullptr) = 0;
    /// The same for put-aside work or a backup: the project as `entry` keeps it against the snapshot it
    /// was based on, new files (kept apart in a put-aside entry) included.
    /// Writes the FMOD project in `projectFolder` as the snapshot `revision` has it into a copy kept with
    /// this computer's own files (one per snapshot, used again once written), and hands back the copy's
    /// ".fspro", empty when the snapshot has none (docs/16, hearing an older version).
    virtual GitOperation *copyFmodProject(const QString &projectFolder, const QString &revision,
                                          std::function<void(const QString &)> onResult) = 0;
    virtual GitOperation *loadPutAsideFmodChanges(const QString &metadataFolder, const PutAsideEntry &entry,
                                                  std::function<void(const FmodFiles &)> onResult,
                                                  const QObject *requester = nullptr) = 0;

    // ---- Git console (Help tab) ----

    // Runs `git <arguments>` in the open project, exactly as typed. Unless `lookOnly`, a safety backup of
    // the files is taken first (`onBackup` gets its ref) and the status is refreshed afterwards.
    // `onResult` always receives git's answer; the operation only fails if it couldn't run at all.
    virtual GitOperation *runConsoleCommand(const QStringList &arguments, bool lookOnly,
                                            std::function<void(const GitResult &)> onResult,
                                            std::function<void(const QString &backupRef)> onBackup = {}) = 0;

    // ---- Actions (docs/15) ----

    /// Saves `action` into the shared history (a new one when its id is new); the team gets it by Sync.
    virtual GitOperation *saveAction(const Action &action) = 0;
    /// Removes the action `id` from the shared history.
    virtual GitOperation *deleteAction(const QString &id) = 0;
    /// Runs `action` with `answers` for the values it asks for: a safety backup first unless every command
    /// only looks, then each step in order. `onOutput` hears about every command as it ends. A failing
    /// step stops the action unless it keeps going.
    virtual GitOperation *runAction(const Action &action, const QHash<QString, QString> &answers,
                                    std::function<void(const ActionOutput &)> onOutput) = 0;

    // ---- Identity ----

    virtual GitOperation *readIdentity(std::function<void(const Identity &)> onResult) = 0;
    virtual GitOperation *saveIdentity(const Identity &identity, bool forAllProjects) = 0;
};

} // namespace gitease::core
