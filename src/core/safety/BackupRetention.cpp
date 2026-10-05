#include "core/safety/BackupRetention.h"

#include <QSet>

#include <algorithm>

namespace gitease::core::BackupRetention {

QList<PutAsideEntry> backupsNewestFirst(const QList<PutAsideEntry> &entries)
{
    QList<PutAsideEntry> backups;
    for (const PutAsideEntry &entry : entries) {
        if (entry.kind == PutAsideEntry::Kind::Backup)
            backups.append(entry);
    }
    std::stable_sort(backups.begin(), backups.end(),
                     [](const PutAsideEntry &a, const PutAsideEntry &b) { return a.ref > b.ref; });
    return backups;
}

QByteArray diffTreeInput(const QList<PutAsideEntry> &backups)
{
    QByteArray input;
    for (const PutAsideEntry &entry : backups) {
        input += entry.id.toLatin1();
        if (!entry.baseId.isEmpty())
            input += ' ' + entry.baseId.toLatin1();
        input += '\n';
    }
    return input;
}

QHash<QString, QStringList> parseHeldObjects(const QByteArray &output)
{
    QHash<QString, QStringList> held;
    QString commit;
    const QList<QByteArray> fields = output.split('\0');
    for (qsizetype i = 0; i < fields.size(); ++i) {
        const QByteArray &field = fields[i];
        if (field.startsWith(':')) {
            ++i;
            const QList<QByteArray> parts = field.mid(1).split(' ');
            if (parts.size() < 5 || commit.isEmpty())
                continue;
            const QString object = QString::fromLatin1(parts[3]);
            const bool removed = parts[4].startsWith('D') || object.count(QLatin1Char('0')) == object.size();
            if (!removed)
                held[commit].append(object);
        } else if (!field.trimmed().isEmpty()) {
            commit = QString::fromLatin1(field.trimmed().split(' ').constFirst());
            held.insert(commit, held.value(commit));
        }
    }
    return held;
}

QHash<QString, qint64> parseObjectSizes(const QByteArray &output)
{
    QHash<QString, qint64> sizes;
    for (const QByteArray &line : output.split('\n')) {
        const QList<QByteArray> parts = line.trimmed().split(' ');
        bool ok = false;
        const qint64 size = parts.size() == 2 ? parts[1].toLongLong(&ok) : 0;
        if (ok)
            sizes.insert(QString::fromLatin1(parts[0]), size);
    }
    return sizes;
}

QList<BackupSize> attributeSizes(const QList<PutAsideEntry> &backupsNewestFirst,
                                 const QHash<QString, QStringList> &heldObjects,
                                 const QHash<QString, qint64> &objectSizes)
{
    QList<BackupSize> sizes;
    sizes.reserve(backupsNewestFirst.size());
    QSet<QString> counted;
    for (const PutAsideEntry &entry : backupsNewestFirst) {
        BackupSize size{entry, 0};
        for (const QString &object : heldObjects.value(entry.id)) {
            if (!counted.contains(object)) {
                counted.insert(object);
                size.bytes += objectSizes.value(object);
            }
        }
        sizes.append(size);
    }
    return sizes;
}

BackupUsage usage(const QList<BackupSize> &sizes)
{
    BackupUsage total;
    total.count = int(sizes.size());
    for (const BackupSize &size : sizes)
        total.bytes += size.bytes;
    return total;
}

QList<PutAsideEntry> toForget(const QList<BackupSize> &newestFirst, const BackupLimits &limits)
{
    QList<PutAsideEntry> forget;
    int kept = 0;
    qint64 keptBytes = 0;
    bool overLimit = false;
    for (qsizetype i = 0; i < newestFirst.size(); ++i) {
        const BackupSize &size = newestFirst[i];
        if (i > 0) {
            overLimit = overLimit || kept >= limits.keep
                        || (limits.maxBytes > 0 && keptBytes + size.bytes > limits.maxBytes);
            if (overLimit) {
                forget.append(size.entry);
                continue;
            }
        }
        ++kept;
        keptBytes += size.bytes;
    }
    return forget;
}

} // namespace gitease::core::BackupRetention
