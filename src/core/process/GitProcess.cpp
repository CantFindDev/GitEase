#include "core/process/GitProcess.h"

#include "core/parsing/ProgressParser.h"
#include "core/process/GitCredentials.h"
#include "platform/IPlatform.h"

#include <QProcess>
#include <QProcessEnvironment>

namespace gitease::core {

GitProcess *GitExecutable::createProcess(GitCommand command, QObject *parent) const
{
    return new GitProcess(*this, std::move(command), parent);
}

GitProcess::GitProcess(GitExecutable executable, GitCommand command, QObject *parent)
    : QObject(parent)
    , m_executable(std::move(executable))
    , m_command(std::move(command))
{
}

void GitProcess::start()
{
    m_process = new QProcess(this);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));           // stable English messages
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0")); // never wait for typing
    env.insert(QStringLiteral("GIT_PAGER"), QStringLiteral("cat"));
    env.insert(QStringLiteral("GIT_EDITOR"), QStringLiteral(":"));        // never open an editor
    if (m_command.readOnly)
        env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0"));
    const QMap<QString, QString> credentials = GitCredentials::environment();
    for (auto it = credentials.cbegin(); it != credentials.cend(); ++it)
        env.insert(it.key(), it.value());
    for (auto it = m_command.extraEnvironment.cbegin(); it != m_command.extraEnvironment.cend(); ++it)
        env.insert(it.key(), it.value());
    m_process->setProcessEnvironment(env);

    // Unquoted UTF-8 paths and no color codes, whatever the user's git config says.
    QStringList arguments{QStringLiteral("-c"), QStringLiteral("core.quotepath=false"),
                          QStringLiteral("-c"), QStringLiteral("color.ui=false")};
    arguments += GitCredentials::configArguments();
    arguments += m_command.arguments;
    m_process->setProgram(m_executable.path);
    m_process->setArguments(arguments);
    if (!m_command.workingDirectory.isEmpty())
        m_process->setWorkingDirectory(m_command.workingDirectory);

    if (m_executable.platform)
        m_executable.platform->prepareGitProcess(*m_process);

    connect(m_process, &QProcess::readyReadStandardOutput, this,
            [this] { m_result.standardOutput += m_process->readAllStandardOutput(); });
    connect(m_process, &QProcess::readyReadStandardError, this, &GitProcess::onStandardError);
    connect(m_process, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) { onFinished(code, status); });
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) { onErrorOccurred(error); });

    m_process->start(QIODevice::ReadWrite);
    if (m_process->state() == QProcess::NotRunning)
        return; // errorOccurred(FailedToStart) has already been handled

    if (!m_command.standardInput.isEmpty())
        m_process->write(m_command.standardInput);
    m_process->closeWriteChannel();
}

void GitProcess::cancel()
{
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
}

void GitProcess::onStandardError()
{
    const QByteArray chunk = m_process->readAllStandardError();
    m_standardError += chunk;
    if (m_command.reportProgress) {
        m_progressBuffer += chunk;
        emitProgressLines(false);
    }
}

void GitProcess::emitProgressLines(bool flushAll)
{
    // Progress lines end with '\r' while updating in place and '\n' when a phase completes.
    qsizetype lineStart = 0;
    for (qsizetype i = 0; i < m_progressBuffer.size(); ++i) {
        const char c = m_progressBuffer[i];
        if (c != '\r' && c != '\n')
            continue;
        const QString line = QString::fromUtf8(m_progressBuffer.mid(lineStart, i - lineStart));
        if (const auto update = parseProgressLine(line))
            emit progress(update->percent, update->phase);
        lineStart = i + 1;
    }
    m_progressBuffer.remove(0, flushAll ? m_progressBuffer.size() : lineStart);
}

void GitProcess::onFinished(int exitCode, int exitStatus)
{
    m_result.started = true;
    m_result.exitCode = exitCode;
    m_result.crashed = exitStatus == QProcess::CrashExit;
    finish();
}

void GitProcess::onErrorOccurred(int error)
{
    if (error != QProcess::FailedToStart)
        return; // crashes are reported through finished()
    m_result.started = false;
    m_result.launchError = m_process->errorString();
    finish();
}

void GitProcess::finish()
{
    if (m_finished)
        return;
    m_finished = true;
    m_result.standardOutput += m_process->readAllStandardOutput();
    m_standardError += m_process->readAllStandardError();
    m_result.standardError = QString::fromUtf8(m_standardError);
    emit finished(m_result);
}

} // namespace gitease::core
