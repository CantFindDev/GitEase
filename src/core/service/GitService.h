#pragma once

#include "core/errors/UserFacingError.h"
#include "core/process/GitProcess.h"
#include "core/service/IGitBackend.h"

#include <QPointer>

namespace gitease::core {

class ScriptedGitOperation;

// IGitBackend implemented by running the git command-line tool.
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

    GitOperation *loadDiff(const FileChange &file, std::function<void(const FileDiff &)> onResult) override;
    GitOperation *saveSnapshot(const QString &message, const QList<FileChange> &files) override;
    GitOperation *discardChanges(const QList<FileChange> &files) override;
    GitOperation *includeCaseRenames(const QList<CaseMismatch> &renames) override;

    GitOperation *loadTimeline(bool allVersions, std::function<void(const Timeline &)> onResult) override;
    GitOperation *loadSnapshotFiles(const Snapshot &snapshot,
                                    std::function<void(const QList<FileChange> &)> onResult) override;
    GitOperation *loadSnapshotDiff(const Snapshot &snapshot, const FileChange &file,
                                   std::function<void(const FileDiff &)> onResult) override;
    GitOperation *restoreFileFromSnapshot(const Snapshot &snapshot, const QString &path) override;

    GitOperation *readIdentity(std::function<void(const Identity &)> onResult) override;
    GitOperation *saveIdentity(const Identity &identity, bool forAllProjects) override;

private:
    ScriptedGitOperation *newOperation(const QString &description);
    ScriptedGitOperation *blockedOperation(const QString &description, UserFacingError reason);
    GitOperation *enqueue(ScriptedGitOperation *operation);
    void addStatusSteps(ScriptedGitOperation &operation);
    void addCaseMismatchSteps(ScriptedGitOperation &operation, const QString &root);
    void replacePendingDiff(GitOperation *operation);

    GitExecutable m_executable;
    RepositoryState *m_state;
    OperationQueue *m_queue;
    QPointer<GitOperation> m_pendingRefresh;
    QPointer<GitOperation> m_pendingDiff;
};

} // namespace gitease::core
