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

    /// The step a long operation is on ("checking", "uploading", …), or empty; the UI words it.
    QString stage() const { return m_stage; }

    /// Work GitEase does by itself on a timer (checking online, telling the team you're here): kept
    /// out of the action log and the command echo, which are about what the person did.
    bool isBackground() const { return m_background; }
    void setBackground(bool background) { m_background = background; }

signals:
    void started();
    void progress(int percent, const QString &phase);
    void finished();
    /// Emitted once, when the operation runs its first command that can change the project.
    void changing();
    /// The operation moved on to `stage`; `count` is how many things that stage handles (0 = not known).
    void stageChanged(const QString &stage, int count);
    /// A git command is about to run as part of this operation.
    void commandStarted(const gitease::core::GitCommand &command);

protected:
    virtual void run() = 0;
    void succeed();
    void fail(UserFacingError error);
    /// Records and announces the step the operation is on.
    void setStage(const QString &stage, int count = 0);

private:
    QString m_description;
    State m_state = State::Pending;
    UserFacingError m_error;
    QString m_stage;
    bool m_background = false;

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

    /// A step that announces the operation is now at `stage` (see GitOperation::stageChanged).
    void addStage(const QString &stage, int count = 0);

    /// Steps that put things back if the operation is cancelled half-way; they run in place of what
    /// was left, and the operation then fails with no error to show. Without them a cancel stops at once.
    void setCancelCleanup(Action cleanup) { m_onCancel = std::move(cleanup); }
    /// True once cancel() was called.
    bool wasCancelled() const { return m_cancelled; }

    /// Stops the running command and the steps after it, running the cancel cleanup first if there is one.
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
    bool m_cleaningUp = false;      ///< the cancel cleanup is running
    Action m_onCancel;
    QPointer<GitProcess> m_cancelledProcess; ///< the command that was running when cancel() came

    QPointer<GitProcess> m_currentProcess;
};

} // namespace gitease::core
