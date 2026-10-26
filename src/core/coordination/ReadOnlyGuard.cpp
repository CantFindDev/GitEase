#include "core/coordination/ReadOnlyGuard.h"

#include "core/fs/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace gitease::core::ReadOnlyGuard {

namespace {

constexpr QFileDevice::Permissions kWriteBits =
    QFileDevice::WriteOwner | QFileDevice::WriteUser | QFileDevice::WriteGroup | QFileDevice::WriteOther;

/// True when `path` (from the lock server) names a file inside the project: never an absolute
/// path or one that climbs out with "..".
bool insideProject(const QString &path)
{
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')))
        return false;
    const QStringList parts = path.split(QLatin1Char('/'));
    return !parts.contains(QStringLiteral("..")) && !parts.contains(QStringLiteral("."));
}

QString recordPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QString(kRecordFile));
}

} // namespace

QStringList othersReserved(const QList<FileLock> &locks)
{
    QStringList paths;
    for (const FileLock &lock : locks) {
        if (!lock.mine && insideProject(lock.path) && !paths.contains(lock.path))
            paths.append(lock.path);
    }
    return paths;
}

Plan plan(const QStringList &reserved, const QList<Marked> &marked, const std::function<OnDisk(const QString &)> &look)
{
    Plan result;
    const QSet<QString> held(reserved.cbegin(), reserved.cend());
    QSet<QString> markedPaths;
    for (const Marked &entry : marked) {
        if (markedPaths.contains(entry.path))
            continue;
        markedPaths.insert(entry.path);
        const OnDisk disk = look(entry.path);
        if (!disk.exists)
            continue; // gone: protected again when it comes back and is still held
        if (!held.contains(entry.path)) {
            if (!disk.writable)
                result.release.append(entry);
        } else if (disk.writable) {
            result.protect.append(entry.path); // written again (a checkout makes a new file)
        } else {
            result.keep.append(entry);
        }
    }
    for (const QString &path : reserved) {
        if (markedPaths.contains(path))
            continue;
        const OnDisk disk = look(path);
        if (disk.exists && disk.writable)
            result.protect.append(path);
    }
    return result;
}

QStringList apply(const QString &root, const QString &localFolder, const QList<FileLock> &locks, bool protecting)
{
    QStringList changed;
    if (root.isEmpty() || localFolder.isEmpty())
        return changed;
    QFile in(recordPath(localFolder));
    const QList<Marked> marked = in.open(QIODevice::ReadOnly) ? readRecord(in.readAll()) : QList<Marked>{};
    in.close();
    const QStringList reserved = protecting ? othersReserved(locks) : QStringList{};
    if (marked.isEmpty() && reserved.isEmpty())
        return changed;

    const Plan steps = plan(reserved, marked, [&root](const QString &path) {
        const QFileInfo info(PathUtils::absolutePath(root, path));
        return OnDisk{info.isFile() && !info.isSymLink(), info.isWritable()};
    });
    if (steps.isEmpty() && steps.keep.size() == marked.size())
        return changed;

    QList<Marked> next = steps.keep;
    for (const QString &path : steps.protect) {
        const QString absolute = PathUtils::absolutePath(root, path);
        const QFileDevice::Permissions before = QFile::permissions(absolute);
        if (QFile::setPermissions(absolute, before & ~kWriteBits)) {
            next.append({path, int(before)});
            changed.append(path);
        }
    }
    for (const Marked &entry : steps.release) {
        const QString absolute = PathUtils::absolutePath(root, entry.path);
        // Only the write rights come back: anything else changed meanwhile stays.
        QFileDevice::Permissions writable = QFileDevice::Permissions::fromInt(entry.permissions) & kWriteBits;
        if (writable == QFileDevice::Permissions())
            writable = QFileDevice::WriteOwner | QFileDevice::WriteUser;
        if (QFile::setPermissions(absolute, QFile::permissions(absolute) | writable))
            changed.append(entry.path);
        else
            next.append(entry); // tried again next time
    }

    if (next.isEmpty()) {
        QFile::remove(recordPath(localFolder));
    } else {
        QDir().mkpath(localFolder);
        QFile out(recordPath(localFolder));
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            out.write(record(next));
    }
    return changed;
}

QList<Marked> readRecord(const QByteArray &json)
{
    QList<Marked> marked;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).object().value(QStringLiteral("files")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (!insideProject(path))
            continue;
        marked.append({path, object.value(QStringLiteral("permissions")).toInt()});
    }
    return marked;
}

QByteArray record(const QList<Marked> &marked)
{
    QJsonArray files;
    for (const Marked &entry : marked)
        files.append(QJsonObject{{QStringLiteral("path"), entry.path}, {QStringLiteral("permissions"), entry.permissions}});
    QJsonObject object;
    object.insert(QStringLiteral("files"), files);
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

} // namespace gitease::core::ReadOnlyGuard
