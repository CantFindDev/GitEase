#pragma once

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

private:
    ScriptedGitOperation *newOperation(const QString &description);
    void addStatusSteps(ScriptedGitOperation &operation);

    GitExecutable m_executable;
    RepositoryState *m_state;
    OperationQueue *m_queue;
    QPointer<GitOperation> m_pendingRefresh;
};

} // namespace gitease::core
