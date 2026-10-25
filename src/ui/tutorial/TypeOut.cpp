#include "ui/tutorial/TypeOut.h"

#include <QTimer>

namespace gitease::ui {

TypeOut::TypeOut(QObject *parent)
    : QObject(parent)
    , m_timer(new QTimer(this))
{
    m_timer->setInterval(kLetterMs);
    connect(m_timer, &QTimer::timeout, this, &TypeOut::step);
}

void TypeOut::start(const QString &text, std::function<void(const QString &shown)> show)
{
    m_timer->stop();
    m_text = text;
    m_shown = 0;
    m_show = std::move(show);
    if (m_show)
        m_show(QString());
    if (m_text.isEmpty()) {
        emit finished();
        return;
    }
    m_timer->start();
}

void TypeOut::finish()
{
    if (!m_timer->isActive())
        return;
    m_timer->stop();
    m_shown = m_text.size();
    if (m_show)
        m_show(m_text);
    emit finished();
}

void TypeOut::stop()
{
    m_timer->stop();
}

bool TypeOut::isRunning() const
{
    return m_timer->isActive();
}

void TypeOut::step()
{
    ++m_shown;
    if (m_shown < m_text.size() && m_text.at(m_shown - 1).isHighSurrogate())
        ++m_shown;
    if (m_show)
        m_show(m_text.left(m_shown));
    if (m_shown >= m_text.size()) {
        m_timer->stop();
        emit finished();
    }
}

} // namespace gitease::ui
