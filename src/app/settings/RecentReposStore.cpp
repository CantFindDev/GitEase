#include "app/settings/RecentReposStore.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace gitease::app {
namespace {

const QString kRecentKey = QStringLiteral("repositories/recent");
const QString kOpenedKey = QStringLiteral("repositories/lastOpened");

// A settings key cannot hold a path with slashes in it, so the folder is stored as its own value
// inside one map rather than as a key of its own.
QString openedKeyFor(const QString &folder)
{
    return QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
}

void removeSameFolder(QStringList &entries, const QString &folder)
{
    const QFileInfo target(folder);
    // QFileInfo equality follows the platform's case rules for paths.
    entries.removeIf([&](const QString &entry) { return QFileInfo(entry) == target; });
}

} // namespace

RecentReposStore::RecentReposStore(QSettings &settings, int maxEntries)
    : m_settings(settings)
    , m_maxEntries(maxEntries)
{
}

QStringList RecentReposStore::existingEntries() const
{
    QStringList entries = storedEntries();
    entries.removeIf([](const QString &entry) { return !QFileInfo(entry).isDir(); });
    return entries;
}

QList<RecentRepo> RecentReposStore::existingProjects() const
{
    QList<RecentRepo> projects;
    for (const QString &folder : existingEntries())
        projects.append({folder, openedAt(folder)});
    return projects;
}

QDateTime RecentReposStore::openedAt(const QString &folder) const
{
    const QVariantMap times = m_settings.value(m_scope + kOpenedKey).toMap();
    return QDateTime::fromString(times.value(openedKeyFor(folder)).toString(), Qt::ISODate);
}

void RecentReposStore::rememberOpened(const QString &folder)
{
    QVariantMap times = m_settings.value(m_scope + kOpenedKey).toMap();
    times.insert(openedKeyFor(folder), QDateTime::currentDateTime().toString(Qt::ISODate));
    // Times for projects that fell off the end of the list would otherwise pile up forever.
    const QStringList kept = storedEntries();
    for (const QString &stored : times.keys()) {
        if (!kept.contains(stored))
            times.remove(stored);
    }
    m_settings.setValue(m_scope + kOpenedKey, times);
}

void RecentReposStore::forgetOpened(const QString &folder)
{
    QVariantMap times = m_settings.value(m_scope + kOpenedKey).toMap();
    times.remove(openedKeyFor(folder));
    m_settings.setValue(m_scope + kOpenedKey, times);
}

void RecentReposStore::add(const QString &folder)
{
    const QString clean = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    QStringList entries = storedEntries();
    removeSameFolder(entries, clean);
    entries.prepend(clean);
    while (entries.size() > m_maxEntries)
        entries.removeLast();
    store(entries);
    rememberOpened(clean);
}

void RecentReposStore::remove(const QString &folder)
{
    QStringList entries = storedEntries();
    removeSameFolder(entries, folder);
    store(entries);
    forgetOpened(folder);
}

QStringList RecentReposStore::storedEntries() const
{
    return m_settings.value(m_scope + kRecentKey).toStringList();
}

void RecentReposStore::store(const QStringList &entries)
{
    m_settings.setValue(m_scope + kRecentKey, entries);
}

} // namespace gitease::app
