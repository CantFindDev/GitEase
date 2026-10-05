#pragma once

#include "core/model/Presence.h"

#include <QElapsedTimer>
#include <QObject>

class QSystemTrayIcon;
class QTimer;

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

/// This person's status across every window (Discord-like, docs/08): the one they chose, turned
/// Idle after Presence::kIdleMinutes without keyboard or mouse in GitEase, and the desktop
/// notifications that Do Not Disturb keeps quiet.
class PresenceTracker final : public QObject {
    Q_OBJECT
public:
    /// The one tracker; `install` must have run first.
    static PresenceTracker &instance();
    /// Creates the tracker, reading the chosen status from `settings`, and starts watching for input.
    static void install(app::AppSettings &settings, QObject *parent);

    /// What the person chose: Online, Do Not Disturb or Invisible.
    core::PresenceStatus chosen() const { return m_chosen; }
    void choose(core::PresenceStatus status);
    /// What the team sees and notifications follow: the choice, or Idle while away.
    core::PresenceStatus effective() const;

    /// Shows a desktop notification, unless the status is Do Not Disturb.
    void notify(const QString &title, const QString &body);
    /// Whether sounds and pop-ups may happen now.
    bool mayNotify() const { return core::Presence::allowsNotifications(effective()); }
    /// Whether sounds and pop-ups about the person with note userId `userId` may happen now.
    bool mayNotifyAbout(const QString &userId) const;
    /// Mutes or unmutes the person with note userId `userId`.
    void setMuted(const QString &userId, bool muted);
    bool isMuted(const QString &userId) const;

signals:
    /// The effective status changed; every open project tells its team.
    void statusChanged(core::PresenceStatus status);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    PresenceTracker(app::AppSettings &settings, QObject *parent);
    /// Announces the effective status when it differs from the last one announced.
    void checkIdle();

    app::AppSettings &m_settings;
    core::PresenceStatus m_chosen = core::PresenceStatus::Online;
    core::PresenceStatus m_announced = core::PresenceStatus::Online;
    QElapsedTimer m_sinceInput;
    QTimer *m_idleCheck;
    QSystemTrayIcon *m_tray = nullptr;
};

} // namespace gitease::ui
