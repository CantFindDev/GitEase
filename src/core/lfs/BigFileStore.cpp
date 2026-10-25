#include "core/lfs/BigFileStore.h"

#include <utility>

namespace gitease::core {

QStringList BigFileStore::indexBlobs(const QByteArray &lsFiles)
{
    QStringList blobs;
    for (const QByteArray &entry : lsFiles.split('\0')) {
        // "<mode> <id> <stage>\t<path>"
        const qsizetype tab = entry.indexOf('\t');
        const QList<QByteArray> parts = entry.left(tab).split(' ');
        if (tab < 0 || parts.size() != 3 || (parts.at(0) != "100644" && parts.at(0) != "100755"))
            continue;
        const QString blob = QString::fromLatin1(parts.at(1));
        if (!blobs.contains(blob))
            blobs.append(blob);
    }
    return blobs;
}

QStringList BigFileStore::windowCommits(const QByteArray &revListParents)
{
    QStringList commits;
    for (const QByteArray &line : revListParents.split('\n')) {
        for (const QByteArray &id : line.trimmed().split(' ')) {
            const QString commit = QString::fromLatin1(id);
            if (id.size() >= 40 && !commits.contains(commit))
                commits.append(commit);
        }
    }
    return commits;
}

QStringList BigFileStore::ids(const QByteArray &lines)
{
    QStringList found;
    for (const QByteArray &line : lines.split('\n')) {
        const QByteArray id = line.trimmed().split(' ').value(0);
        if (id.size() >= 40)
            found.append(QString::fromLatin1(id));
    }
    return found;
}

StoreClearPlan BigFileStore::plan(const QHash<QString, qint64> &sizes, const QSet<QString> &uploaded,
                                  const QSet<QString> &keep, const QSet<QString> &ownWork)
{
    StoreClearPlan plan;
    QStringList stored = sizes.keys();
    stored.sort(); // the same order every time
    for (const QString &id : std::as_const(stored)) {
        if (!uploaded.contains(id) || keep.contains(id))
            continue;
        if (ownWork.contains(id)) {
            ++plan.kept;
            continue;
        }
        plan.remove.append(id);
        plan.bytes += sizes.value(id);
    }
    return plan;
}

bool BigFileStore::isDue(bool enabled, const QDateTime &last, const QDateTime &now)
{
    if (!enabled)
        return false;
    return !last.isValid() || last > now || last.addDays(kEveryDays) <= now;
}

} // namespace gitease::core
