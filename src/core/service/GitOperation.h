#pragma once

#include "core/errors/UserFacingError.h"
#include "core/process/GitProcess.h"

#include <QList>
#include <QObject>
#include <QPointer>

#include <functional>
#include <optional>

namespace gitease::core {

// Handle for one user-level action (which may run several git commands).
// Handles are owned by the OperationQueue and deleted shortly after finished().
class GitOperation : public QObject {
    Q_OBJECT
public:
    enum class State { Pending, Running, Succeeded, Failed };

    explicit GitOperation(QString description, QObject *parent = nullptr);

    QString description() const { return m_description; }
    State state() const { return m_state; }
    bool isFinished() const { return m_state == State::Succeeded || m_state == State::Failed; }
    const UserFacingError &error() const { return m_error; }

    void start();
    virtual void cancel() {}

signals:
    void started();
    void progress(int percent, const QString &phase);
    void finished();
    /// Emitted once, when the operation runs its first command that can change the project.
    void changing();

protected:
    virtual void run() = 0;
    void succeed();
    void fail(UserFacingError error);

private:
    QString m_description;
    State m_state = State::Pending;
    UserFacingError m_error;

protected:
    bool m_changing = false; ///< `changing()` was emitted
};

// An operation built from ordered steps. Each step either runs a git command and hands the
// result to a handler, or runs a plain action. Handlers may add more steps or call fail().
class ScriptedGitOperation final : public GitOperation {
    Q_OBJECT
public:
    using ResultHandler = std::function<void(ScriptedGitOperation &, const GitResult &)>;
    using Action = std::function<void(ScriptedGitOperation &)>;

    ScriptedGitOperation(QString description, GitExecutable executable, QObject *parent = nullptr);

    // Without a handler, a failed command fails the whole operation with a translated error.
    // Steps added from inside a running step run right after it, in the order they were added.
    void addCommand(GitCommand command, ResultHandler onResult = {});
    void addAction(Action action);

    // Stops after the current step and reports success.
    void finishEarly()
    {
        m_steps.clear();
        if (m_insertPosition > 0)
            m_insertPosition = 0;
    }

    void failWith(const GitCommand &command, const GitResult &result);
    void failWith(UserFacingError error) { fail(std::move(error)); }

    void cancel() override;

protected:
    void run() override;

private:
    struct Step {
        std::optional<GitCommand> command;
        ResultHandler onResult;
        Action action;
    };

    void runNextStep();
    void addStep(Step step);
    template<typename Callback> void runStepCallback(Callback &&callback);

    GitExecutable m_executable;
    QList<Step> m_steps;
    qsizetype m_insertPosition = -1; // -1: append; otherwise the next insert index
    bool m_cancelled = false;

    QPointer<GitProcess> m_currentProcess;
};

} // namespace gitease::core
