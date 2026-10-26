#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/Coordination.h"
#include "core/model/LineUp.h"
#include "core/local/GiteaseFolder.h"
#include "core/process/GitProcess.h"
#include "core/service/IGitBackend.h"

#include <QHash>
#include <QSet>
#include <QPointer>

#include <memory>
#include <optional>

namespace gitease::core {

class ScriptedGitOperation;

// IGitBackend implemented by running the git command-line tool.
// Implementation split: GitService.cpp (projects, changes, timeline, identity),
// GitServiceVersions.cpp (versions, visiting, bringing in, decisions),
// GitServicePutAside.cpp (put aside, bring back, backups), GitServiceOnline.cpp (download, publish, sync),
// GitServiceConflicts.cpp (both sides of a file, saving a combined file),
// GitServiceLargeFiles.cpp (big files and the reservations that go with them),
// GitServiceIgnore.cpp (leaving files out), GitServiceWording.cpp (fixing unpublished snapshots' wording),
// GitServiceRenames.cpp (renaming a version for everyone), GitServiceServers.cpp (several servers).
class GitService final : public IGitBackend {
    Q_OBJECT
public:
    GitService(GitExecutable executable, QObject *parent = nullptr);

    RepositoryState *state() const override { return m_state; }
    OperationQueue *queue() const override { return m_queue; }

    GitOperation *inspectFolder(const QString &folder,
                                std::function<void(const FolderInspection &)> onResult) override;
    GitOperation *createRepository(const QString &folder) override;
    GitOperation *openRepository(const QString &root) override;
    void closeRepository() override;
    GitOperation *refreshStatus() override;

    GitOperation *loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult,
                           const QObject *requester = nullptr) override;
    GitOperation *saveSnapshot(const QString &message, const QList<FileChange> &files, const QString &note = {},
                               const QStringList &noteMentions = {}, const QStringList &tags = {}) override;
    GitOperation *discardChanges(const QList<FileChange> &files,
                                 std::function<void(const QString &backupRef)> onBackup = {}) override;
    GitOperation *includeCaseRenames(const QList<CaseMismatch> &renames) override;

    GitOperation *loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult) override;
    GitOperation *loadActivity(std::function<void(const QList<Snapshot> &)> onResult) override;
    GitOperation *loadSnapshotFiles(const Snapshot &snapshot,
                                    std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                   std::function<void(const FileDiff &)> onResult,
                                   const QObject *requester = nullptr) override;
    GitOperation *restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path,
                                          const QString &pathInSnapshot = {}) override;
    GitOperation *restoreFilesFromSnapshot(const Snapshot &snapshot, const QStringList &paths) override;
    GitOperation *loadFileHistory(const QString &path, std::function<void(const QList<FileVersion> &)> onResult,
                                  int limit = 200) override;
    GitOperation *extractObject(const QString &object, const QString &suffix,
                                std::function<void(const QString &file)> onResult) override;
    GitOperation *extractFileVersion(const Snapshot &snapshot, const QString &pathInSnapshot,
                                     std::function<void(const QString &file)> onResult) override;
    GitOperation *loadFileVersionDiff(const Snapshot &snapshot, const FileChange &file,
                                      std::function<void(const FileDiff &)> onResult,
                                      const QObject *requester = nullptr) override;
    GitOperation *restoreFileAsCopy(const Snapshot &snapshot, const QString &path,
                                    std::function<void(const QString &copyPath)> onResult = {},
                                    const QString &pathInSnapshot = {}) override;

    GitOperation *loadVersions(std::function<void(const QList<VersionInfo> &)> onResult) override;
    GitOperation *createVersion(const QString &name, const QString &fromSnapshotId = {}) override;
    GitOperation *switchVersion(const QString &name) override;
    GitOperation *renameVersion(const QString &name, const QString &newName) override;
    GitOperation *loadServers(std::function<void(const QList<ServerInfo> &)> onResult) override;
    GitOperation *addServer(const QString &url, const QString &label, std::function<void(const QString &remote)> onAdded = {}) override;
    GitOperation *setServerLabel(const QString &remote, const QString &label) override;
    GitOperation *setServerCopyOnly(const QString &remote, bool copyOnly) override;
    GitOperation *switchServer(const QString &remote) override;
    GitOperation *removeServer(const QString &remote) override;
    GitOperation *deleteVersion(const QString &name) override;

    GitOperation *visitSnapshot(const Snapshot &snapshot) override;
    GitOperation *returnToLatest() override;
    GitOperation *fixSnapshotWording(const Snapshot &snapshot, const QString &message,
                                     std::function<void(const QString &before, const QString &after)> onDone = {}) override;
    GitOperation *undoFixWording(const QString &version, const QString &rewrittenTip, const QString &originalTip) override;
    GitOperation *reverseSnapshot(const Snapshot &snapshot) override;
    GitOperation *rewindVersion(const Snapshot &snapshot,
                                std::function<void(const QString &before, const QString &after)> onDone = {}) override;
    GitOperation *undoRewind(const QString &version, const QString &rewoundTo, const QString &originalTip) override;
    GitOperation *rewindOnlineVersion(const Snapshot &snapshot, const QString &reason,
                                      std::function<void(const QString &before, const QString &after)> onDone = {}) override;
    GitOperation *fixOnlineSnapshotWording(const Snapshot &snapshot, const QString &message, const QString &reason) override;

    GitOperation *previewBringIn(const QString &version,
                                 std::function<void(const BringInPreview &)> onResult) override;
    GitOperation *bringInVersion(const QString &version) override;
    GitOperation *lineUpVersions(const QStringList &versions, bool upload) override;
    GitOperation *saveAction(const Action &action) override;
    GitOperation *deleteAction(const QString &id) override;
    GitOperation *runAction(const Action &action, const QHash<QString, QString> &answers,
                            std::function<void(const ActionOutput &)> onOutput) override;

    GitOperation *resolveConflict(const QString &path, ConflictChoice choice) override;
    GitOperation *loadConflict(const QString &path, std::function<void(const ConflictFile &)> onResult) override;
    GitOperation *resolveConflictWithContent(const QString &path, const QByteArray &content) override;
    GitOperation *finishDecisions() override;
    GitOperation *cancelDecisions() override;

    GitOperation *putAside(std::function<void(const QString &ref)> onPutAside = {}) override;
    GitOperation *putAsideFiles(const QStringList &paths) override;
    GitOperation *checkBringBack(const PutAsideEntry &entry,
                                 std::function<void(const QList<FileChange> &files, const QStringList &clashes)> onResult) override;
    GitOperation *bringBack(const PutAsideEntry &entry, const BringBackRequest &request = {},
                            std::function<void(const BringBackResult &)> onResult = {}) override;
    GitOperation *undoBringBack(const BringBackResult &result) override;
    GitOperation *forgetPutAside(const PutAsideEntry &entry) override;
    GitOperation *forgetAllBackups() override;
    GitOperation *loadBackupUsage(std::function<void(const BackupUsage &)> onResult) override;
    GitOperation *previewIgnore(const QString &line, std::function<void(const IgnorePreview &)> onResult) override;
    GitOperation *ignorePath(const QString &line, bool stopKeeping) override;
    GitOperation *applyIgnoreTemplate(const QString &templateId) override;
    GitOperation *stopLeavingOut(const QStringList &lines) override;
    GitOperation *loadLeftOut(std::function<void(const QList<LeftOutMatch> &)> onResult) override;
    GitOperation *stopLeavingOutPath(const QString &path, bool isFolder) override;
    GitOperation *removeLeaveOutRule(const QString &listPath, int line, const QString &pattern) override;
    GitOperation *saveLeaveOutList(const QByteArray &contents) override;
    GitOperation *saveTagLists(const std::optional<QList<SnapshotTag>> &conventions,
                               const std::optional<QList<TagDefinition>> &tags) override;
    GitOperation *saveVersionColor(const QString &name, int index) override;
    GitOperation *saveProjectLook(const ProjectConfig::ProjectLook &look, const QByteArray &picturePng = {}) override;
    GitOperation *saveMainFile(const std::optional<QString> &path) override;
    GitOperation *saveAutoReserve(const ProjectConfig::AutoReserve &settings) override;
    GitOperation *saveOtherVersions(const ProjectConfig::OtherVersions &settings) override;
    GitOperation *publishPresence(PresenceStatus status, const QByteArray &picture, const QString &soundFile = {}) override;
    void setBackupLimits(const BackupLimits &limits) override;
    GitOperation *loadPutAsideFiles(const PutAsideEntry &entry,
                                    std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadPutAsideDiff(const PutAsideEntry &entry, const FileChange &file,
                                   std::function<void(const FileDiff &)> onResult,
                                   const QObject *requester = nullptr) override;

    GitOperation *cloneProject(const QString &url, const QString &folder) override;
    GitOperation *makePracticeProject(const PracticeProject &project, const QString &folder,
                                      const QString &onlineFolder, bool practice) override;
    GitOperation *saveAsPracticeTeammate(const PracticeProject &project, const PracticeChange &change,
                                         const QString &onlineFolder) override;
    GitOperation *changePracticeFile(const PracticeChange &change) override;
    GitOperation *publishProject(const QString &url) override;
    GitOperation *checkOnline() override;
    GitOperation *downloadBigFilesAhead(qint64 maxFileBytes,
                                        std::function<void(const AheadPlan &, const QStringList &people)> onStart) override;
    bool isDownloadingAhead() const override { return !m_ahead.isNull(); }
    GitOperation *loadBigFileSpace(int keepDays, std::function<void(const BigFileSpace &)> onResult) override;
    GitOperation *clearOldBigFiles(int keepDays, bool onlyWhenDue,
                                   std::function<void(const BigFileSpace &)> onResult = {}) override;
    GitOperation *sync() override;
    GitOperation *overwriteOnlineVersion(bool keepOnlineSnapshots, const QString &reason) override;
    GitOperation *uploadVersionAgain() override;
    GitOperation *loadTidyCandidates(std::function<void(const QStringList &)> onResult) override;
    GitOperation *forgetCopies(const QStringList &versions) override;

    GitOperation *loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult) override;
    GitOperation *setLargeFileTypes(const QStringList &patterns, const QStringList &stopTracking = {}) override;
    GitOperation *saveLargeFileList(const QByteArray &contents) override;
    GitOperation *storeBigFilesSeparately(const QStringList &add, const QStringList &convert) override;

    GitOperation *refreshLocks() override;
    GitOperation *lockFile(const QString &path) override;
    GitOperation *unlockFile(const QString &path) override;
    GitOperation *reserveChangedFiles() override;
    GitOperation *giveBackAutoReserved() override;
    GitOperation *findOtherVersionChanges() override;
    void setOnlineAccount(const QString &login) override { m_onlineAccount = login; }

    GitOperation *loadProjectFiles(ProjectSide side, std::function<void(const ProjectFiles &)> onResult) override;
    GitOperation *loadOnlineDifferences(std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadProjectFilePreview(const FileChange &file, ProjectSide side, bool compare,
                                         std::function<void(const FileDiff &)> onResult,
                                         const QObject *requester = nullptr) override;
    GitOperation *loadFmodChanges(const QString &metadataFolder, const Snapshot &snapshot,
                                  std::function<void(const FmodFiles &)> onResult,
                                  const QObject *requester = nullptr) override;
    GitOperation *copyFmodProject(const QString &projectFolder, const QString &revision,
                                  std::function<void(const QString &)> onResult) override;
    GitOperation *loadPutAsideFmodChanges(const QString &metadataFolder, const PutAsideEntry &entry,
                                          std::function<void(const FmodFiles &)> onResult,
                                          const QObject *requester = nullptr) override;

    GitOperation *loadNotes(std::function<void(const NoteSources &)> onResult) override;
    GitOperation *addNote(const Snapshot &target, const QString &file, const QString &text,
                          const QStringList &mentions = {}) override;
    GitOperation *correctSnapshotTitle(const Snapshot &target, const QString &title) override;
    GitOperation *setSnapshotTags(const Snapshot &target, const QStringList &ids) override;
    GitOperation *saveProducerTag(const QString &sourceFile) override;
    GitOperation *holdFileNote(const QString &file, const QString &text, const QStringList &mentions = {}) override;
    GitOperation *changeHeldNote(const Note &note, const std::optional<QString> &text) override;
    GitOperation *editNote(const Note &note, const QString &text, const QStringList &mentions = {}) override;
    GitOperation *deleteNote(const Note &note) override;

    GitOperation *runConsoleCommand(const QStringList &arguments, bool lookOnly,
                                    std::function<void(const GitResult &)> onResult,
                                    std::function<void(const QString &backupRef)> onBackup = {}) override;

    GitOperation *readIdentity(std::function<void(const Identity &)> onResult) override;
    GitOperation *saveIdentity(const Identity &identity, bool forAllProjects) override;

private:
    /// Rewrites the project's settings (config.json) with `change`, writes `files` (project paths
    /// under `.gitease/`; nullopt removes one), and keeps them in the shared history as one commit
    /// titled `message` when anything changed; no snapshot. `description` names the operation.
    GitOperation *saveProjectConfig(const QString &description, std::function<QByteArray(const QByteArray &)> change,
                                    const QString &message, const QList<std::pair<QString, std::optional<QByteArray>>> &files = {});
    /// Changes for the shared history (docs/06): (path inside it, contents; nullopt removes the file).
    using SharedFiles = QList<std::pair<QString, std::optional<QByteArray>>>;
    /// Writes `files` into the shared history as one commit titled `message` when anything changed
    /// (its first commit starts from the settings in the project's last snapshot), refreshes the local
    /// copy of the settings and shares the change online in the background. Fails the operation on error.
    void addWriteSharedSteps(ScriptedGitOperation &operation, const QString &root, const SharedFiles &files, const QString &message);
    /// The same, for files only known once the step runs.
    void addWriteSharedSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<SharedFiles> files,
                             const QString &message);
    /// Commits `tree` (path inside the shared history to blob id) with `parents` and moves the shared
    /// history to it from `expected` (empty: it must not exist yet), then calls `then`. `quiet`
    /// stops silently on an error instead of failing the operation.
    void addCommitSharedSteps(ScriptedGitOperation &operation, const QString &root, const QHash<QString, QString> &tree,
                              const QStringList &parents, const QString &message, const QString &expected, bool quiet,
                              std::function<void(ScriptedGitOperation &, const QString &commit)> then);
    /// Puts the shared histories `mine` and `theirs` together file by file (SharedRecords::planMerge;
    /// config.json key by key, a note file entry by entry), never failing the operation.
    void addMergeSharedSteps(ScriptedGitOperation &operation, const QString &root, const QString &mine, const QString &theirs,
                             std::function<void(ScriptedGitOperation &, const QString &commit)> then);
    /// Puts this computer's shared history and the fetched online copy together and uploads the
    /// result; never fails.
    void addShareSteps(ScriptedGitOperation &operation, const QString &root);
    /// Rewrites the local copy of the shared settings (SharedRecords::mirrorFolder) when the shared
    /// history moved; never fails.
    void addMirrorSharedSteps(ScriptedGitOperation &operation, const QString &root);
    /// Reads note file `notePath` (".gitease/notes/...") from the shared history, or else from the last
    /// snapshot (a note from before), into `content`; it stays empty when neither has it.
    void addReadSharedFileSteps(ScriptedGitOperation &operation, const QString &root, const QString &notePath,
                                std::shared_ptr<std::optional<QByteArray>> content);
    /// Fetches the online shared history and shares this computer's, as a background operation,
    /// when the project is online.
    void shareInBackground();

    /// Edits (a text) or deletes (none) the user's own `note`, as editNote and deleteNote describe.
    GitOperation *changeNote(const Note &note, const std::optional<QString> &text, const QStringList &mentions);

    ScriptedGitOperation *newOperation(const QString &description);
    ScriptedGitOperation *blockedOperation(const QString &description, UserFacingError reason);
    GitOperation *enqueue(ScriptedGitOperation *operation);
    void addStatusSteps(ScriptedGitOperation &operation);
    void addCaseMismatchSteps(ScriptedGitOperation &operation, const QString &root);
    /// Puts `.gitease/` back to the last snapshot after a safety backup, once per distinct `repair`.
    void repairGiteaseFolder(const GiteaseRepair &repair);
    // Drops the preview still waiting for `requester`, if any, and remembers `operation` as its
    // waiting one instead. Other screens' waiting previews are left alone.
    void replacePendingDiff(const QObject *requester, GitOperation *operation);

    /// Writes `lines` into GitEase's section of .gitignore and saves it as its own snapshot with
    /// `message` (`messageWhenForgetting` when saved files stopped being kept, with `stopKeeping`).
    GitOperation *leaveOut(const QStringList &lines, bool stopKeeping, const QString &message,
                           const QString &messageWhenForgetting, const QStringList &remove = {});
    /// Rewrites the project list `listPath` with `change` (given what it holds now) and saves it as its
    /// own snapshot with `message`, built in a separate list of staged files like leaveOut. When any of
    /// `mustShow` is still left out afterwards, the list is put back as it was and the operation fails.
    /// A `change` that changes nothing fails with `unchangedError`.
    GitOperation *changeIgnoreList(const QString &listPath, std::function<QByteArray(const QByteArray &)> change,
                                   const QString &message, const QStringList &mustShow, const QString &unchangedError);
    /// Saves what the separate list of staged files in `environment` holds. When the latest snapshot is on
    /// this computer only, on no other version and has no notes or tags, the change goes into it instead
    /// (and a snapshot left with no change is taken off), its old tip kept under refs/gitease/before-fold/.
    void addSaveIntoLatestSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                                const QMap<QString, QString> &environment);

    /// The local branch that is this person's copy of `version` (docs/03).
    QString localBranch(const QString &version) const;
    /// The version a local branch stands for; empty for someone else's copy.
    QString versionOfBranch(const QString &branch) const;
    /// Reads (or picks and stores) the personal id and turns the project's plain branches into
    /// personal copies, once; an unborn first branch is pointed at its copy too.
    void addPersonalVersionSteps(ScriptedGitOperation &operation, const QString &root);
    /// Adopts a plain branch `version` made by another program meanwhile, when there is no copy of it yet.
    void addAdoptPlainVersionSteps(ScriptedGitOperation &operation, const QString &root, const QString &version);
    /// Gives the first server's copies named `gitease/<id>@<server>/` their plain names where nothing is lost.
    void addFoldFirstServerCopySteps(ScriptedGitOperation &operation, const QString &root, const QString &id, const QStringList &branches);

    /// The history lock as this computer last fetched it: the commit holding it, and what it says.
    struct LockState {
        QString commit;
        std::optional<HistoryLock> record;
    };
    /// Adds GitEase's fetch lines for the lock and rewrite records to the project's remote, once.
    void addFetchRefspecSteps(ScriptedGitOperation &operation, const QString &root);
    /// Renames this person's `name` to `clean` (checked) for everyone when it is online (docs/14):
    /// Sync-first, a safety pointer, then one all-or-nothing upload with a rename record. Otherwise,
    /// or when the host already renamed it, only here (plus the record).
    void addRenameSteps(ScriptedGitOperation &operation, const QString &root, const QString &name, const QString &clean);
    /// Makes and uploads the record of `name` becoming `clean` at `tip`; with `moveName`, in the same
    /// upload as the new name online and the old one's removal.
    void addRenameRecordSteps(ScriptedGitOperation &operation, const QString &root, const QString &name,
                              const QString &clean, const QString &tip, bool moveName);
    /// Renames this computer's copy of `name` to `clean`, with its online partner and the visit return.
    void addLocalRenameSteps(ScriptedGitOperation &operation, const QString &root, const QString &name, const QString &clean);
    /// The ref to bring in for `source` (a version, or "<remote>:<version>" from another server,
    /// fetched first); fails the operation when that server hasn't got it.
    QString addBringInSourceSteps(ScriptedGitOperation &operation, const QString &root, const QString &source);
    /// Puts "<server's label>'s <version>" into `shown`, for the snapshot and the decisions screen.
    /// Works out how `ref` comes into the current version (chooseBringInWay) into `way`; anything
    /// unexpected leaves Join, the way that changes nothing already there.
    static void addChooseBringInWaySteps(ScriptedGitOperation &operation, const QString &root, const QString &ref,
                                         std::shared_ptr<BringInWay> way);
    /// Brings `ref` into the current version `current` the way chooseBringInWay picks, its join titled
    /// `message` and its decisions naming `shown`; unsaved work is put aside as `putAsideReason` first,
    /// unless that is empty. Leaves `*waiting` true when files wait for decisions;
    /// a failure undoes it, gives the unsaved work back and fails the operation.
    void addBringInRefSteps(ScriptedGitOperation &operation, const QString &root, const QString &ref,
                            std::shared_ptr<QString> shown, std::shared_ptr<QString> message, const QString &current,
                            std::shared_ptr<bool> waiting, const QString &putAsideReason = QString());
    /// Lining up (GitServiceLineUp.cpp): brings in the plan's next ref, or once none is left moves the
    /// versions, uploads them and gives the unsaved work back. Keeps what is left in gitease.lineuppending.
    void addLineUpNextSteps(ScriptedGitOperation &operation, const QString &root, const QString &current,
                            std::shared_ptr<LineUpPlan> plan);
    /// Runs step `index` of a running action and then the rest (GitServiceActions.cpp).
    struct ActionRun;
    void addActionStepSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<ActionRun> run, int index);
    void addLineUpDoneSteps(ScriptedGitOperation &operation, const QString &root, const QString &current,
                            const LineUpPlan &plan);
    void addServerLabelSteps(ScriptedGitOperation &operation, const QString &root, const Servers::BringInSource &source,
                             std::shared_ptr<QString> shown);
    /// Reads the project's servers into `servers`.
    void addLoadServersSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QList<ServerInfo>> servers);
    /// Renames this computer's copies after the rename records fetched from the online copy, once each,
    /// and tells the state which it followed; never fails.
    void addFollowRenamesSteps(ScriptedGitOperation &operation, const QString &root);
    /// Reads the fetched history lock into `lock` and tells the state who holds it, if someone else does.
    void addReadLockSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<LockState> lock);
    /// Stores `json` as `fileName` in a commit of its own (not on any version) and gives its id in `commit`.
    void addRecordCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &fileName,
                              const QByteArray &json, const QString &message, std::shared_ptr<QString> commit);
    /// Stores each (name, contents) of `files` in one commit of its own and gives its id in `commit`.
    void addRecordCommitSteps(ScriptedGitOperation &operation, const QString &root,
                              const QList<std::pair<QString, QByteArray>> &files, const QString &message,
                              std::shared_ptr<QString> commit);
    /// Reads the team's statuses fetched from the online copy into the state, keeping a copy of each
    /// person's sound tag in the local folder; never fails.
    void addReadPresenceSteps(ScriptedGitOperation &operation, const QString &root);
    /// Fills `records[at]`'s soundPath with this computer's copy of the sound in presence `commit`,
    /// reading it from git only when no copy of that exact sound is kept yet; never fails.
    void addReadSoundSteps(ScriptedGitOperation &operation, const QString &root, const QString &commit,
                           std::shared_ptr<QList<PresenceRecord>> records, qsizetype at);
    /// Takes the history lock for `version` (docs/13) in `name`'s name, saying `reason`, and gives the
    /// commit holding it in `lockCommit`; fails when someone else holds it or got there first.
    void addTakeLockSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, const QString &reason,
                          std::shared_ptr<QString> name, std::shared_ptr<QString> lockCommit);
    /// Removes rewrite records older than `Coordination::kRecordDays` from the online copy; never fails.
    void addForgetOldRewritesSteps(ScriptedGitOperation &operation, const QString &root);
    /// Gives the history lock back online if it is still the one in `lockCommit`; never fails.
    void addReleaseLockSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QString> lockCommit);
    /// Puts this computer's copy of `version` onto rewritten online history (docs/13): for each new
    /// rewrite record, a pointer first, then a move or a replay of the person's own snapshots.
    void addRepairSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                        std::function<void(ScriptedGitOperation &, const UserFacingError &)> onFail);

    /// What rewording works through: the commits to copy, oldest first, their copies, and the tips.
    struct Rewording {
        QString oldHead;
        QString newHead;
        QStringList commits;          ///< the snapshot being fixed, then every later one up to the tip
        QHash<QString, QString> copy; ///< old id → new id
    };
    /// Makes `snapshot` (with `message`) and every later one of `version` again from the same trees,
    /// keeps a pointer to the old tip and moves this person's copy to the new one, if nothing moved it.
    void addRewordSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                        const Snapshot &snapshot, const QString &message, std::shared_ptr<Rewording> work);

    /// Adds `operation` to the project's action log when it ends, if it changed anything (docs/05).
    void recordInActionLog(GitOperation *operation);

    // Guard rails shared by actions that move the project folder to another snapshot.
    std::optional<UserFacingError> blockedWhileDeciding() const;
    std::optional<UserFacingError> blockedBeforeFirstSnapshot() const;

    // The version unsaved work belongs to right now (empty while visiting an old snapshot).
    QString currentVersionForKeeping() const;

    /// SafetyPoints::addCreateSteps, then queues tidyBackups() to run once this operation is over.
    void addCreateBackupSteps(ScriptedGitOperation &operation, const QString &root, const QString &reason,
                              const QString &versionName, std::shared_ptr<QString> createdRef = {});
    /// Queues one quiet operation that forgets the safety copies beyond m_backupLimits. A second
    /// request while one waits is dropped.
    void tidyBackups();

    // Applies a kept entry onto the (clean) project folder. Clashing files wait for decisions.
    void addApplyEntrySteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry);
    /// Applies `taken` (all or part of `entry`) onto the folder; the entry then holds `rest`, or goes
    /// when `rest` is empty. Files the snapshot changed meanwhile wait for decisions, `rest` kept aside.
    void addApplyKeptSteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry,
                           const QString &taken, const QString &rest, std::shared_ptr<bool> waiting = {});

    /// The folder before a bring-back that may stop for decisions; Cancel returns to it.
    static constexpr const char *kBringBackBefore = "refs/gitease/pending/bring-back-before";
    /// What stays in the entry once a bring-back waiting for decisions is finished.
    static constexpr const char *kBringBackRest = "refs/gitease/pending/bring-back-rest";
    // Brings back the newest work that was put aside automatically when leaving `version`.
    // Unless `allowMovedBase`, only work based on exactly the current snapshot is brought back.
    /// Runs `move` (a switch) after the unsaved work went aside as `kept`. When it fails because a program
    /// changed files meanwhile (GE-206) and `mayRetry`, those go aside too, joined into `kept`, and it is tried
    /// once more; on failure `undo` runs, the work comes back and the error is shown.
    void addMoveFolderSteps(ScriptedGitOperation &operation, const QString &root, const GitCommand &move, const QString &reason,
                            const QString &leaving, std::shared_ptr<QString> kept, bool mayRetry,
                            std::function<void(ScriptedGitOperation &)> undo);
    /// After opening: clears what a GitEase stopped half-way left behind and gives back work it never
    /// returned (OpenRepairs), then reads the status again.
    void addOpenRepairSteps(ScriptedGitOperation &operation, const QString &root);
    void addAutoBringBackSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                               bool allowMovedBase);

    /// After an online check: records the files changed online that this person is working on too
    /// (unsaved, or in snapshots not uploaded yet), with who changed each. Never fails the check.
    void addOnlineClashSteps(ScriptedGitOperation &operation, const QString &root);

    // Syncing (GitServiceOnline.cpp). Each step list ends the sync itself: done, waiting for decisions, or failed.
    void addSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addIntegrateSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addPushSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addFinishSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version);
    /// After a sync that succeeded: sends the version to the copy-only servers, then finishes.
    void addSyncedSteps(ScriptedGitOperation &operation, const QString &root, const QString &version);
    /// Sends `version` to every copy-only server (docs/14); a refused copy is left alone and noted.
    void addCopyServersSteps(ScriptedGitOperation &operation, const QString &root, const QString &version);
    void addStopSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                          const UserFacingError &error);
    void addContinueReplaySteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                bool syncPending);
    /// Once every replayed snapshot is in: a sync uploads, a bring-in that put snapshots on top tidies up
    /// and gives the unsaved work back.
    void addReplayDoneSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool syncPending);

    // Writes the shared list of big file kinds (.gitattributes) and saves it (addSaveIntoLatestSteps).
    // Does nothing at all when the file already says exactly this.
    void addLargeFileTypeSteps(ScriptedGitOperation &operation, const QString &root,
                               const QStringList &add, const QStringList &remove);
    // The same for any change to the list: `change` gives the new file from the old one, and `message`
    // names the snapshot (empty: named after the kinds stored alongside).
    void addLargeFileListSteps(ScriptedGitOperation &operation, const QString &root,
                               std::function<QByteArray(const QByteArray &)> change, const QString &message);

    // Reserving a file only makes sense in an open project that other people can see.
    std::optional<UserFacingError> blockedBeforeReserving() const;

    // Reads locks from the online copy into the state. Never fails the operation it is part of.
    void addLockSteps(ScriptedGitOperation &operation, const QString &root);

    /// The git remote of the server this computer syncs with (the first server unless another was chosen).
    QString server() const;
    /// The server as PersonalVersions names copies: empty for the first server, whatever its remote is called.
    QString copiesServer() const;
    /// The chosen server's copy of `version`, refs/remotes/<server>/<version>.
    QString onlineRef(const QString &version) const;

    /// The online copy of the version being worked on (refs/remotes/<server>/<version>), or empty
    /// while visiting, before the first snapshot or when the project isn't online.
    QString onlineRefForCurrentVersion() const;
    /// Measures the big-file store and, with `clear`, removes what BigFileStore::plan allows.
    GitOperation *bigFileStoreOperation(int keepDays, bool clear, bool onlyWhenDue,
                                        std::function<void(const BigFileSpace &)> onResult);

    GitExecutable m_executable;
    QString m_onlineAccount;
    BackupLimits m_backupLimits;
    bool m_tidyQueued = false;
    bool m_caseScanRunning = false; ///< a capital-letter check is running in the background; one at a time
    bool m_caseScanAgain = false;   ///< a refresh came while it ran: check again before showing its answer
    RepositoryState *m_state;
    OperationQueue *m_queue;
    OperationQueue *m_aheadQueue;     ///< downloads ahead of time, beside m_queue (docs/17 TA-1)
    QPointer<GitOperation> m_ahead;   ///< the one running or waiting
    QString m_aheadTip;               ///< the online snapshot the last download ahead finished for
    QSet<QString> m_autoTried;        ///< files reserving by itself tried (or the person gave back) while they stayed changed
    QPointer<GitOperation> m_autoReserving; ///< the reserving by itself running or waiting
    QPointer<GitOperation> m_otherVersionsLook; ///< the look through other versions running or waiting (docs/17 TA-5)
    QString m_otherVersionsKey;       ///< what the last look through other versions saw: settings, HEAD and every tip
    QString m_locksReadFor;           ///< the project whose reservations the server last answered for
    QPointer<GitOperation> m_pendingRefresh;
    QPointer<GitOperation> m_pendingRepair;
    QStringList m_lastRepair; ///< the paths the last repair was for; a failed one is not retried in a loop
    QHash<const QObject *, QPointer<GitOperation>> m_pendingDiffs; // one waiting preview per screen
};

} // namespace gitease::core
