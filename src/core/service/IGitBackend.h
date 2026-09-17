#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/FileDiff.h"
#include "core/model/FolderInspection.h"
#include "core/model/Identity.h"
#include "core/model/Snapshot.h"
#include "core/model/Timeline.h"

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
    virtual GitOperation *loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult) = 0;

    // Saves exactly `files` as a new snapshot. Fails with IdentityMissing if no name/email is set.
    virtual GitOperation *saveSnapshot(const QString &message, const QList<FileChange> &files) = 0;

    // Puts `files` back to how they were in the last snapshot, after making a safety backup.
    virtual GitOperation *discardChanges(const QList<FileChange> &files) = 0;

    // Makes Git record renames that only changed capital letters.
    virtual GitOperation *includeCaseRenames(const QList<CaseMismatch> &renames) = 0;

    // ---- Timeline ----

    // Snapshots arranged into version lanes. `allVersions` = every version; otherwise only the
    // current version's own line of snapshots. Empty before the first snapshot.
    virtual GitOperation *loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult) = 0;

    // The files a snapshot changed compared with the snapshot before it.
    virtual GitOperation *loadSnapshotFiles(const Snapshot &snapshot,
                                            std::function<void(const QList<FileChange> &)> onResult) = 0;

    // What `file` looked like before and after `snapshot`. A newer request replaces one that hasn't started.
    virtual GitOperation *loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult) = 0;

    // Puts `path` back to how it was in `snapshot` and saves that as a new snapshot.
    // History is never rewritten; the current files are backed up first.
    virtual GitOperation *restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path) = 0;

    // ---- Identity ----

    virtual GitOperation *readIdentity(std::function<void(const Identity &)> onResult) = 0;
    virtual GitOperation *saveIdentity(const Identity &identity, bool forAllProjects) = 0;
};

} // namespace gitease::core
