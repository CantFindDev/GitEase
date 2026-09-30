#include "core/service/GitOperation.h"

#include "core/errors/GitErrorTranslator.h"

#include <QMetaObject>

namespace gitease::core {

GitOperation::GitOperation(QString description, QObject *parent)
    : QObject(parent)
    , m_description(std::move(description))
{
}

void GitOperation::start()
{
    if (m_state != State::Pending)
        return;
    m_state = State::Running;
    emit started();
    run();
}

void GitOperation::succeed()
{
    if (isFinished())
        return;
    m_state = State::Succeeded;
    emit finished();
}

void GitOperation::fail(UserFacingError error)
{
    if (isFinished())
        return;
    m_state = State::Failed;
    m_error = std::move(error);
    emit finished();
}

ScriptedGitOperation::ScriptedGitOperation(QString description, GitExecutable executable,
                                           QObject *parent)
    : GitOperation(std::move(description), parent)
    , m_executable(std::move(executable))
{
}

void ScriptedGitOperation::addCommand(GitCommand command, ResultHandler onResult)
{
    addStep({std::move(command), std::move(onResult), {}});
}

void ScriptedGitOperation::addAction(Action action)
{
    addStep({std::nullopt, {}, std::move(action)});
}

void ScriptedGitOperation::addStep(Step step)
{
    if (m_insertPosition < 0)
        m_steps.append(std::move(step));
    else
        m_steps.insert(m_insertPosition++, std::move(step));
}

template<typename Callback>
void ScriptedGitOperation::runStepCallback(Callback &&callback)
{
    m_insertPosition = 0;
    std::forward<Callback>(callback)();
    m_insertPosition = -1;
}

void ScriptedGitOperation::failWith(const GitCommand &command, const GitResult &result)
{
    fail(GitErrorTranslator::translate(command, result));
}

void ScriptedGitOperation::cancel()
{
    m_cancelled = true;
    finishEarly();
    if (m_currentProcess)
        m_currentProcess->cancel();
}

void ScriptedGitOperation::run()
{
    runNextStep();
}

void ScriptedGitOperation::runNextStep()
{
    if (isFinished())
        return;
    if (m_steps.isEmpty()) {
        succeed();
        return;
    }

    Step step = m_steps.takeFirst();
    if (!step.command) {
        runStepCallback([&] { step.action(*this); });
        // Continue from the event loop so long chains of actions don't grow the stack.
        QMetaObject::invokeMethod(this, &ScriptedGitOperation::runNextStep, Qt::QueuedConnection);
        return;
    }

    if (!step.command->readOnly && !m_changing) {
        m_changing = true;
        emit changing();
    }
    GitProcess *process = m_executable.createProcess(*step.command, this);
    m_currentProcess = process;
    connect(process, &GitProcess::progress, this, &GitOperation::progress);
    connect(process, &GitProcess::finished, this,
            [this, process, handler = std::move(step.onResult)](const GitResult &result) {
                process->deleteLater();
                m_currentProcess = nullptr;
                if (m_cancelled) {
                    fail({}); // failed without a user-facing error: nothing to show
                    return;
                }
                runStepCallback([&] {
                    if (handler)
                        handler(*this, result);
                    else if (!result.succeeded())
                        failWith(process->command(), result);
                });
                runNextStep();
            });
    process->start();
}

} // namespace gitease::core
