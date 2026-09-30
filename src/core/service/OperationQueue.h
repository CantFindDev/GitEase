#pragma once

#include <QObject>
#include <QPointer>
#include <QQueue>

namespace gitease::core {

class GitOperation;

// Runs one operation at a time for a repository, in the order they were added.
class OperationQueue final : public QObject {
    Q_OBJECT
public:
    explicit OperationQueue(QObject *parent = nullptr);

    // Takes ownership. The operation starts from the event loop, so callers can connect first.
    void enqueue(GitOperation *operation);

    bool isBusy() const { return m_current != nullptr || !m_pending.isEmpty(); }
    GitOperation *currentOperation() const { return m_current; }

    // Removes an operation that hasn't started yet. Returns false if it's already running or done.
    bool removePending(GitOperation *operation);

    // Drops operations that haven't started and cancels the running one.
    void cancelAll();

signals:
    void busyChanged(bool busy);
    void operationStarted(gitease::core::GitOperation *operation);
    /// The running operation is about to change the project (its first writing command).
    void operationChanging(gitease::core::GitOperation *operation);

private:
    void startNext();

    QQueue<QPointer<GitOperation>> m_pending;
    QPointer<GitOperation> m_current;
    bool m_startScheduled = false;
};

} // namespace gitease::core
