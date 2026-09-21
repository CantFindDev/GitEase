#pragma once

#include "core/process/GitCommand.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QProcess;

namespace gitease::platform {
class IPlatform;
}

namespace gitease::core {

class GitProcess;

// Where git lives plus the OS hooks needed to launch it. Cheap to copy.
struct GitExecutable {
    QString path;
    const platform::IPlatform *platform = nullptr;

    GitProcess *createProcess(GitCommand command, QObject *parent) const;
};

// Runs one git command asynchronously. Emits finished() exactly once.
class GitProcess final : public QObject {
    Q_OBJECT
public:
    GitProcess(GitExecutable executable, GitCommand command, QObject *parent = nullptr);

    void start();
    void cancel();
    const GitCommand &command() const { return m_command; }

signals:
    void progress(int percent, const QString &phase);
    void finished(const gitease::core::GitResult &result);

private:
    void onStandardError();
    void onFinished(int exitCode, int exitStatus);
    void onErrorOccurred(int error);
    void emitProgressLines(bool flushAll);
    void finish();

    // Writes how the command ended: exit code, how long it took, and the output when it failed.
    void logOutcome() const;

    GitExecutable m_executable;
    GitCommand m_command;
    QProcess *m_process = nullptr;
    GitResult m_result;
    QByteArray m_standardError;
    QByteArray m_progressBuffer;
    bool m_finished = false;
    QElapsedTimer m_startedAt;
};

} // namespace gitease::core
