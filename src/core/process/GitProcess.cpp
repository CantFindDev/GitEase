#include "core/process/GitProcess.h"

#include "core/log/Log.h"
#include "core/parsing/ProgressParser.h"
#include "core/process/GitCredentials.h"
#include "core/process/GitIdentity.h"
#include "platform/IPlatform.h"

#include <QElapsedTimer>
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
    const QMap<QString, QString> identity = GitIdentity::environment();
    for (auto it = identity.cbegin(); it != identity.cend(); ++it)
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

    if (m_executable.platform) {
        m_executable.platform->prepareGitProcess(*m_process);
        if (m_command.lowPriority)
            m_executable.platform->lowerPriority(*m_process);
    }

    connect(m_process, &QProcess::readyReadStandardOutput, this,
            [this] { m_result.standardOutput += m_process->readAllStandardOutput(); });
    connect(m_process, &QProcess::readyReadStandardError, this, &GitProcess::onStandardError);
    connect(m_process, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) { onFinished(code, status); });
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) { onErrorOccurred(error); });

    // Every git call GitEase makes is written down: the arguments, where it ran, how it ended
    // and how long it took. docs/10 calls this the one feature that solves most bugs here.
    m_startedAt.start();
    qCDebug(logGit).noquote() << Log::describeCommand(m_executable.path, arguments)
                              << (m_command.workingDirectory.isEmpty()
                                      ? QString()
                                      : QStringLiteral("  in: ") + m_command.workingDirectory);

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
    logOutcome();
    emit finished(m_result);
}

void GitProcess::logOutcome() const
{
    const qint64 tookMs = m_startedAt.isValid() ? m_startedAt.elapsed() : 0;
    const QString what = Log::describeCommand(m_executable.path, m_command.arguments);

    // Not starting at all, or crashing, is the only thing here that is definitely wrong.
    if (!m_result.started) {
        qCWarning(logGit).noquote() << what << QStringLiteral("could not start:") << m_result.launchError;
        return;
    }
    if (m_result.crashed) {
        qCWarning(logGit).noquote() << what + QStringLiteral(" -> crashed after ")
                                           + QString::number(tookMs) + QStringLiteral(" ms");
        return;
    }

    // Every invocation is written down, whatever it returned (docs/10). A non-zero exit is not
    // logged as a problem: half the commands here are questions, and "rev-parse --verify
    // MERGE_HEAD" returning 1 is the answer "no", not a failure.
    // Built by joining, never with arg(): a git format string is full of %(refname) and %00, and
    // arg() would substitute into those and quietly corrupt the exit code.
    QString line = what + QStringLiteral(" -> exit ") + QString::number(m_result.exitCode)
                 + QStringLiteral(" in ") + QString::number(tookMs) + QStringLiteral(" ms");
    if (m_result.exitCode != 0) {
        QString tail = m_result.standardError.trimmed();
        if (tail.isEmpty())
            tail = QString::fromUtf8(m_result.standardOutput).trimmed();
        if (tail.size() > Log::kMaxOutputChars)
            tail = tail.left(Log::kMaxOutputChars) + QStringLiteral(" ...(cut)");
        if (!tail.isEmpty())
            line += QLatin1Char('\n') + tail;
    }
    qCInfo(logGit).noquote() << line;
}

} // namespace gitease::core
