#include "core/resources/ResourcePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace gitease::core::ResourcePaths {
namespace {

// The folder a test pointed us at, or empty when we should search as usual.
QString &overrideDirectory()
{
    static QString directory;
    return directory;
}

// The first of `candidates` that is really a folder, cleaned up, or empty when none is.
QString firstExistingDirectory(const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (!candidate.isEmpty() && QFileInfo(candidate).isDir())
            return QDir::cleanPath(candidate);
    }
    return {};
}

} // namespace

QString directory()
{
    if (const QString &forced = overrideDirectory(); !forced.isEmpty())
        return forced;

    QStringList candidates;
#ifdef GITEASE_SOURCE_RESOURCE_DIR
    // Debug builds only: the files in the source tree, so hot reload watches what the owner edits.
    candidates.append(QStringLiteral(GITEASE_SOURCE_RESOURCE_DIR));
#endif
    const QDir beside(QCoreApplication::applicationDirPath());
    candidates.append(beside.filePath(QStringLiteral("resources")));
    candidates.append(beside.filePath(QStringLiteral("../Resources/resources"))); // inside a macOS bundle
    return firstExistingDirectory(candidates);
}

QString file(const QString &relative)
{
    const QString root = directory();
    return root.isEmpty() ? QString() : QDir(root).filePath(relative);
}

void setOverride(const QString &path)
{
    overrideDirectory() = path.isEmpty() ? QString() : QDir::cleanPath(path);
}

} // namespace gitease::core::ResourcePaths
