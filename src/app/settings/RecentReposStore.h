#pragma once

#include <QDateTime>
#include <QList>
#include <QStringList>

class QSettings;

namespace gitease::app {

// One project in the recent list: where it is, and when it was last opened. The time is what the
// welcome screen shows, so somebody with ten projects can tell which one they were working in.
struct RecentRepo {
    QString folder;
    QDateTime lastOpened; // invalid for an entry stored before GitEase remembered the time
};

// Most-recently-opened projects, newest first.
class RecentReposStore {
public:
    static constexpr int kDefaultMaxEntries = 10;

    explicit RecentReposStore(QSettings &settings, int maxEntries = kDefaultMaxEntries);

    // Stored entries whose folder still exists.
    QStringList existingEntries() const;
    // The same list, with the time each one was last opened.
    QList<RecentRepo> existingProjects() const;

    /// Keeps the list under `scope` ("profiles/<id>/"): each profile has its own projects.
    void setScope(const QString &scope) { m_scope = scope; }

    void add(const QString &folder);
    void remove(const QString &folder);

private:
    QStringList storedEntries() const;
    void store(const QStringList &entries);
    // folder -> when it was last opened, kept beside the list so the list's format is unchanged.
    QDateTime openedAt(const QString &folder) const;
    void rememberOpened(const QString &folder);
    void forgetOpened(const QString &folder);

    QSettings &m_settings;
    int m_maxEntries;
    QString m_scope;
};

} // namespace gitease::app
