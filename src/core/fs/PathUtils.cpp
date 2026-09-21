#include "core/fs/PathUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>

namespace gitease::core::PathUtils {

QString absolutePath(const QString &repositoryRoot, const QString &repoRelativePath)
{
    return QDir::cleanPath(QDir(repositoryRoot).filePath(repoRelativePath));
}

QString displayPath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

QString shortPath(const QString &path, int tailParts)
{
    if (path.isEmpty())
        return {};
    QString cleaned = QDir::cleanPath(path);

    // Inside the person's own folder, "~" says more than their user name repeated on every screen.
    const QString home = QDir::cleanPath(QDir::homePath());
    bool insideHome = false;
    if (!home.isEmpty() && (cleaned == home || cleaned.startsWith(home + QLatin1Char('/')))) {
        cleaned = QLatin1String("~") + cleaned.mid(home.size());
        insideHome = true;
    }

    QStringList parts = cleaned.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return displayPath(cleaned);
    const int keep = std::max(tailParts, 1);
    QString joined;
    if (parts.size() <= keep + 1) {
        joined = parts.join(QLatin1Char('/'));
    } else {
        QStringList shown{parts.first(), QStringLiteral("…")};
        shown += parts.mid(parts.size() - keep);
        joined = shown.join(QLatin1Char('/'));
    }
    if (!insideHome && cleaned.startsWith(QLatin1Char('/')))
        joined.prepend(QLatin1Char('/'));
    return QDir::toNativeSeparators(joined);
}

bool isCaseOnlyRename(const QString &from, const QString &to)
{
    return from != to && from.compare(to, Qt::CaseInsensitive) == 0;
}

QList<QStringList> caseOnlyCollisions(const QStringList &paths)
{
    QHash<QString, QStringList> byFoldedPath;
    QStringList order; // keep results in input order
    for (const QString &path : paths) {
        const QString key = path.toCaseFolded();
        QStringList &group = byFoldedPath[key];
        if (group.isEmpty())
            order.append(key);
        if (!group.contains(path))
            group.append(path);
    }

    QList<QStringList> collisions;
    for (const QString &key : std::as_const(order)) {
        if (byFoldedPath.value(key).size() > 1)
            collisions.append(byFoldedPath.value(key));
    }
    return collisions;
}

bool exceedsPathLimit(const QString &absolutePath, int limit)
{
    // The limit counts the terminating NUL, so a path may use at most limit - 1 characters.
    return limit > 0 && QDir::toNativeSeparators(QDir::cleanPath(absolutePath)).size() >= limit;
}

bool isSameOrInside(const QString &path, const QString &folder)
{
    const QFileInfo pathInfo(path);
    const QFileInfo folderInfo(folder);
    // QFileInfo equality respects the platform's case rules.
    for (QFileInfo current = pathInfo; ; current = QFileInfo(current.absolutePath())) {
        if (current == folderInfo)
            return true;
        if (current.isRoot() || current.absolutePath() == current.absoluteFilePath())
            return false;
    }
}

} // namespace gitease::core::PathUtils
