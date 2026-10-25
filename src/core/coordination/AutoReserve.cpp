#include "core/coordination/AutoReserve.h"

#include "core/lfs/LargeFileTypes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace gitease::core::AutoReserve {

const QStringList &textKindPatterns()
{
    static const QStringList patterns{
        QStringLiteral("*.unity"),      QStringLiteral("*.prefab"), QStringLiteral("*.asset"),
        QStringLiteral("*.mat"),        QStringLiteral("*.anim"),   QStringLiteral("*.controller"),
        QStringLiteral("*.overrideController"), QStringLiteral("*.playable"), QStringLiteral("*.tscn"),
        QStringLiteral("*.tres"),       QStringLiteral("*.ma"),
    };
    return patterns;
}

bool versionIsOff(const QString &version, const QStringList &patterns)
{
    for (const QString &pattern : patterns) {
        // Anchored, and a star stays inside one part of the name: "release/*" is not "release/a/b".
        const QRegularExpression matcher(QRegularExpression::wildcardToRegularExpression(pattern.trimmed()));
        if (matcher.isValid() && matcher.match(version).hasMatch())
            return true;
    }
    return false;
}

bool inSkippedFolder(const QString &path, const QStringList &folders)
{
    for (QString folder : folders) {
        folder.replace(QLatin1Char('\\'), QLatin1Char('/'));
        while (folder.startsWith(QLatin1Char('/')))
            folder.remove(0, 1);
        while (folder.endsWith(QLatin1Char('/')))
            folder.chop(1);
        if (folder.isEmpty())
            continue;
        if (path.startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive))
            return true;
    }
    return false;
}

QStringList toReserve(const QList<FileChange> &files, const QStringList &bigPatterns, const ProjectConfig::AutoReserve &settings,
                      const QString &version, const QList<FileLock> &locks, const QSet<QString> &tried)
{
    QStringList paths;
    if (!settings.enabled || versionIsOff(version, settings.offVersions))
        return paths;
    QStringList patterns = bigPatterns;
    if (settings.textKinds)
        patterns += textKindPatterns();
    if (patterns.isEmpty())
        return paths;
    for (const FileChange &file : files) {
        // A new file is only here: nobody else can be changing it.
        if (file.kind != ChangeKind::Modified && file.kind != ChangeKind::Deleted && file.kind != ChangeKind::Renamed)
            continue;
        const QString path = file.kind == ChangeKind::Renamed && !file.originalPath.isEmpty() ? file.originalPath : file.path;
        if (paths.contains(path) || tried.contains(path) || lockFor(locks, path))
            continue;
        if (!LargeFileTypes::matches(path, patterns) || inSkippedFolder(path, settings.skippedFolders))
            continue;
        paths.append(path);
    }
    return paths;
}

QStringList toGiveBack(const QStringList &autoReserved, const QList<FileLock> &locks, const QList<FileChange> &files)
{
    QSet<QString> touched;
    for (const FileChange &file : files) {
        touched.insert(file.path);
        if (!file.originalPath.isEmpty())
            touched.insert(file.originalPath);
    }
    QStringList paths;
    for (const QString &path : autoReserved) {
        const FileLock *lock = lockFor(locks, path);
        if (lock && lock->mine && !touched.contains(path) && !paths.contains(path))
            paths.append(path);
    }
    return paths;
}

QStringList stillHeld(const QStringList &autoReserved, const QList<FileLock> &locks)
{
    if (locks.isEmpty())
        return autoReserved;
    QStringList held;
    for (const QString &path : autoReserved) {
        const FileLock *lock = lockFor(locks, path);
        if (lock && lock->mine && !held.contains(path))
            held.append(path);
    }
    return held;
}

QStringList readRecord(const QByteArray &json)
{
    QStringList paths;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).object().value(QStringLiteral("paths")).toArray()) {
        const QString path = value.toString();
        if (!path.isEmpty() && !paths.contains(path))
            paths.append(path);
    }
    return paths;
}

QByteArray record(const QStringList &paths)
{
    QJsonObject object;
    object.insert(QStringLiteral("paths"), QJsonArray::fromStringList(paths));
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

} // namespace gitease::core::AutoReserve
