#pragma once

#include <QStringList>

class QSettings;

namespace gitease::app {

// Most-recently-opened projects, newest first.
class RecentReposStore {
public:
    static constexpr int kDefaultMaxEntries = 10;

    explicit RecentReposStore(QSettings &settings, int maxEntries = kDefaultMaxEntries);

    // Stored entries whose folder still exists.
    QStringList existingEntries() const;

    void add(const QString &folder);
    void remove(const QString &folder);

private:
    QStringList storedEntries() const;
    void store(const QStringList &entries);

    QSettings &m_settings;
    int m_maxEntries;
};

} // namespace gitease::app
