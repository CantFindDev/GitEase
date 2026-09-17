#include "app/settings/RecentReposStore.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace gitease::app {
namespace {

const QString kRecentKey = QStringLiteral("repositories/recent");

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

void RecentReposStore::add(const QString &folder)
{
    const QString clean = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    QStringList entries = storedEntries();
    removeSameFolder(entries, clean);
    entries.prepend(clean);
    while (entries.size() > m_maxEntries)
        entries.removeLast();
    store(entries);
}

void RecentReposStore::remove(const QString &folder)
{
    QStringList entries = storedEntries();
    removeSameFolder(entries, folder);
    store(entries);
}

QStringList RecentReposStore::storedEntries() const
{
    return m_settings.value(kRecentKey).toStringList();
}

void RecentReposStore::store(const QStringList &entries)
{
    m_settings.setValue(kRecentKey, entries);
}

} // namespace gitease::app
