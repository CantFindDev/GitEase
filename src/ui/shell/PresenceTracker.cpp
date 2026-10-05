#include "ui/shell/PresenceTracker.h"

#include "app/settings/AppSettings.h"

#include <QApplication>
#include <QEvent>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

namespace gitease::ui {
namespace {

/// The tracker `install` made.
PresenceTracker *&theTracker()
{
    static PresenceTracker *tracker = nullptr;
    return tracker;
}

} // namespace

PresenceTracker &PresenceTracker::instance()
{
    Q_ASSERT(theTracker());
    return *theTracker();
}

void PresenceTracker::install(app::AppSettings &settings, QObject *parent)
{
    if (!theTracker())
        theTracker() = new PresenceTracker(settings, parent);
}

PresenceTracker::PresenceTracker(app::AppSettings &settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_chosen(core::Presence::statusFromKey(settings.presenceStatus()))
    , m_idleCheck(new QTimer(this))
{
    m_announced = m_chosen;
    m_sinceInput.start();
    qApp->installEventFilter(this);
    m_idleCheck->setInterval(30 * 1000);
    connect(m_idleCheck, &QTimer::timeout, this, &PresenceTracker::checkIdle);
    m_idleCheck->start();
}

void PresenceTracker::choose(core::PresenceStatus status)
{
    m_chosen = status;
    m_settings.setPresenceStatus(core::Presence::statusKey(status));
    m_sinceInput.restart();
    checkIdle();
}

core::PresenceStatus PresenceTracker::effective() const
{
    if (m_chosen == core::PresenceStatus::Online && m_sinceInput.elapsed() > qint64(core::Presence::kIdleMinutes) * 60 * 1000)
        return core::PresenceStatus::Idle;
    return m_chosen;
}

void PresenceTracker::notify(const QString &title, const QString &body)
{
    if (!mayNotify() || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    if (!m_tray) {
        m_tray = new QSystemTrayIcon(qApp->windowIcon(), this);
        m_tray->setToolTip(QStringLiteral("GitEase"));
        connect(m_tray, &QSystemTrayIcon::messageClicked, this, [] {
            if (QWidget *window = qApp->activeWindow() ? qApp->activeWindow() : (qApp->topLevelWidgets().isEmpty() ? nullptr : qApp->topLevelWidgets().constFirst())) {
                window->showNormal();
                window->raise();
                window->activateWindow();
            }
        });
    }
    m_tray->show();
    m_tray->showMessage(title, body, qApp->windowIcon());
}

bool PresenceTracker::mayNotifyAbout(const QString &userId) const
{
    return mayNotify() && !isMuted(userId);
}

void PresenceTracker::setMuted(const QString &userId, bool muted)
{
    QStringList list = m_settings.mutedPeople();
    list.removeAll(userId);
    if (muted)
        list.append(userId);
    m_settings.setMutedPeople(list);
}

bool PresenceTracker::isMuted(const QString &userId) const
{
    return m_settings.mutedPeople().contains(userId);
}

bool PresenceTracker::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::Wheel: {
        const bool wasIdle = effective() == core::PresenceStatus::Idle;
        m_sinceInput.restart();
        if (wasIdle)
            checkIdle();
        break;
    }
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void PresenceTracker::checkIdle()
{
    const core::PresenceStatus now = effective();
    if (now == m_announced)
        return;
    m_announced = now;
    emit statusChanged(now);
}

} // namespace gitease::ui
