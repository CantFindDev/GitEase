#pragma once

#include "core/errors/UserFacingError.h"
#include "core/local/GiteaseFolder.h"
#include "core/process/GitProcess.h"
#include "core/service/IGitBackend.h"

#include <QHash>
#include <QPointer>

#include <optional>

namespace gitease::core {

class ScriptedGitOperation;

// IGitBackend implemented by running the git command-line tool.
// Implementation split: GitService.cpp (projects, changes, timeline, identity),
// GitServiceVersions.cpp (versions, visiting, bringing in, decisions),
// GitServicePutAside.cpp (put aside, bring back, backups), GitServiceOnline.cpp (download, publish, sync),
// GitServiceConflicts.cpp (both sides of a file, saving a combined file),
// GitServiceLargeFiles.cpp (big files and the reservations that go with them).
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
                               const QStringList &noteMentions = {}) override;
    GitOperation *discardChanges(const QList<FileChange> &files,
                                 std::function<void(const QString &backupRef)> onBackup = {}) override;
    GitOperation *includeCaseRenames(const QList<CaseMismatch> &renames) override;

    GitOperation *loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult) override;
    GitOperation *loadSnapshotFiles(const Snapshot &snapshot,
                                    std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                   std::function<void(const FileDiff &)> onResult,
                                   const QObject *requester = nullptr) override;
    GitOperation *restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path,
                                          const QString &pathInSnapshot = {}) override;
    GitOperation *loadFileHistory(const QString &path, std::function<void(const QList<FileVersion> &)> onResult,
                                  int limit = 200) override;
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
    GitOperation *deleteVersion(const QString &name) override;

    GitOperation *visitSnapshot(const Snapshot &snapshot) override;
    GitOperation *returnToLatest() override;

    GitOperation *previewBringIn(const QString &version,
                                 std::function<void(const BringInPreview &)> onResult) override;
    GitOperation *bringInVersion(const QString &version) override;

    GitOperation *resolveConflict(const QString &path, ConflictChoice choice) override;
    GitOperation *loadConflict(const QString &path, std::function<void(const ConflictFile &)> onResult) override;
    GitOperation *resolveConflictWithContent(const QString &path, const QByteArray &content) override;
    GitOperation *finishDecisions() override;
    GitOperation *cancelDecisions() override;

    GitOperation *putAside(std::function<void(const QString &ref)> onPutAside = {}) override;
    GitOperation *checkBringBack(const PutAsideEntry &entry,
                                 std::function<void(const QList<FileChange> &files, const QStringList &clashes)> onResult) override;
    GitOperation *bringBack(const PutAsideEntry &entry, const BringBackRequest &request = {},
                            std::function<void(const BringBackResult &)> onResult = {}) override;
    GitOperation *undoBringBack(const BringBackResult &result) override;
    GitOperation *forgetPutAside(const PutAsideEntry &entry) override;
    GitOperation *loadPutAsideFiles(const PutAsideEntry &entry,
                                    std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadPutAsideDiff(const PutAsideEntry &entry, const FileChange &file,
                                   std::function<void(const FileDiff &)> onResult,
                                   const QObject *requester = nullptr) override;

    GitOperation *cloneProject(const QString &url, const QString &folder) override;
    GitOperation *publishProject(const QString &url) override;
    GitOperation *checkOnline() override;
    GitOperation *sync() override;

    GitOperation *loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult) override;
    GitOperation *setLargeFileTypes(const QStringList &patterns, const QStringList &stopTracking = {}) override;
    GitOperation *storeBigFilesSeparately(const QStringList &add, const QStringList &convert) override;

    GitOperation *refreshLocks() override;
    GitOperation *lockFile(const QString &path) override;
    GitOperation *unlockFile(const QString &path) override;
    void setOnlineAccount(const QString &login) override { m_onlineAccount = login; }

    GitOperation *loadProjectFiles(ProjectSide side, std::function<void(const ProjectFiles &)> onResult) override;
    GitOperation *loadOnlineDifferences(std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadProjectFilePreview(const FileChange &file, ProjectSide side, bool compare,
                                         std::function<void(const FileDiff &)> onResult,
                                         const QObject *requester = nullptr) override;

    GitOperation *loadNotes(std::function<void(const NoteSources &)> onResult) override;
    GitOperation *addNote(const Snapshot &target, const QString &file, const QString &text,
                          const QStringList &mentions = {}) override;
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

    // Guard rails shared by actions that move the project folder to another snapshot.
    std::optional<UserFacingError> blockedWhileDeciding() const;
    std::optional<UserFacingError> blockedBeforeFirstSnapshot() const;

    // The version unsaved work belongs to right now (empty while visiting an old snapshot).
    QString currentVersionForKeeping() const;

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
    void addAutoBringBackSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                               bool allowMovedBase);

    // Syncing (GitServiceOnline.cpp). Each step list ends the sync itself: done, waiting for decisions, or failed.
    void addSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addIntegrateSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addPushSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry);
    void addFinishSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version);
    void addStopSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                          const UserFacingError &error);
    void addContinueReplaySteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                bool syncPending);

    // Writes the shared list of big file kinds (.gitattributes) and saves it as its own snapshot.
    // Does nothing at all when the file already says exactly this.
    void addLargeFileTypeSteps(ScriptedGitOperation &operation, const QString &root,
                               const QStringList &add, const QStringList &remove);

    // Reserving a file only makes sense in an open project that other people can see.
    std::optional<UserFacingError> blockedBeforeReserving() const;

    // Reads locks from the online copy into the state. Never fails the operation it is part of.
    void addLockSteps(ScriptedGitOperation &operation, const QString &root);

    /// The online copy of the version being worked on (refs/remotes/origin/<version>), or empty
    /// while visiting, before the first snapshot or when the project isn't online.
    QString onlineRefForCurrentVersion() const;

    GitExecutable m_executable;
    QString m_onlineAccount;
    RepositoryState *m_state;
    OperationQueue *m_queue;
    QPointer<GitOperation> m_pendingRefresh;
    QPointer<GitOperation> m_pendingRepair;
    QStringList m_lastRepair; ///< the paths the last repair was for; a failed one is not retried in a loop
    QHash<const QObject *, QPointer<GitOperation>> m_pendingDiffs; // one waiting preview per screen
};

} // namespace gitease::core
