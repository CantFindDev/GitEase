#include "core/service/OperationQueue.h"

#include "core/service/GitOperation.h"

#include <QMetaObject>

namespace gitease::core {

OperationQueue::OperationQueue(QObject *parent)
    : QObject(parent)
{
}

void OperationQueue::enqueue(GitOperation *operation)
{
    const bool wasBusy = isBusy();
    operation->setParent(this);
    m_pending.enqueue(operation);
    if (!wasBusy)
        emit busyChanged(true);

    if (!m_current && !m_startScheduled) {
        m_startScheduled = true;
        QMetaObject::invokeMethod(this, &OperationQueue::startNext, Qt::QueuedConnection);
    }
}

bool OperationQueue::removePending(GitOperation *operation)
{
    const qsizetype index = m_pending.indexOf(operation);
    if (index < 0)
        return false;
    m_pending.removeAt(index);
    operation->deleteLater();
    if (!isBusy())
        emit busyChanged(false);
    return true;
}

void OperationQueue::cancelAll()
{
    while (!m_pending.isEmpty()) {
        if (GitOperation *operation = m_pending.dequeue())
            operation->deleteLater();
    }
    if (m_current)
        m_current->cancel();
    else
        emit busyChanged(false);
}

void OperationQueue::startNext()
{
    m_startScheduled = false;
    if (m_current)
        return;

    while (!m_pending.isEmpty() && !m_current)
        m_current = m_pending.dequeue();
    if (!m_current) {
        emit busyChanged(false);
        return;
    }

    GitOperation *operation = m_current;
    connect(operation, &GitOperation::finished, this, [this, operation] {
        operation->deleteLater();
        m_current = nullptr;
        startNext();
    }, Qt::QueuedConnection); // let other listeners of finished() run before the handle goes away
    connect(operation, &GitOperation::changing, this, [this, operation] { emit operationChanging(operation); });
    emit operationStarted(operation);
    operation->start();
}

} // namespace gitease::core
