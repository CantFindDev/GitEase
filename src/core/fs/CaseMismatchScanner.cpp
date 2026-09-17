#include "core/fs/CaseMismatchScanner.h"

#include <QDir>
#include <QHash>

namespace gitease::core {

QList<CaseMismatch> findCaseMismatches(const QString &repositoryRoot, const QStringList &trackedPaths)
{
    // folder (as spelled on disk, repo-relative) -> (case-folded entry name -> real entry name)
    QHash<QString, QHash<QString, QString>> listings;
    const auto realName = [&](const QString &folder, const QString &name) -> QString {
        auto it = listings.find(folder);
        if (it == listings.end()) {
            QHash<QString, QString> entries;
            const QDir dir(folder.isEmpty() ? repositoryRoot : QDir(repositoryRoot).filePath(folder));
            const QStringList names =
                dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            for (const QString &entry : names)
                entries.insert(entry.toCaseFolded(), entry);
            it = listings.insert(folder, entries);
        }
        return it->value(name.toCaseFolded());
    };

    QList<CaseMismatch> mismatches;
    for (const QString &tracked : trackedPaths) {
        const QStringList parts = tracked.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QStringList onDisk;
        bool exists = true;
        for (const QString &part : parts) {
            const QString actual = realName(onDisk.join(QLatin1Char('/')), part);
            if (actual.isEmpty()) {
                exists = false;
                break;
            }
            onDisk.append(actual);
        }
        const QString diskPath = onDisk.join(QLatin1Char('/'));
        if (exists && diskPath != tracked)
            mismatches.append({tracked, diskPath});
    }
    return mismatches;
}

} // namespace gitease::core
