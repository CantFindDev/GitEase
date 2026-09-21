#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core::PathUtils {

// Joins a repository root and a repo-relative ('/'-separated) path.
QString absolutePath(const QString &repositoryRoot, const QString &repoRelativePath);

// Path as the user should see it (native separators).
QString displayPath(const QString &path);

// The same path, shortened to something a person can read at a glance: the home folder becomes "~",
// and a long path keeps its start and its last `tailParts` folders with an ellipsis in between.
// Nobody needs to read the middle of a path; they need to know which folder they are in.
QString shortPath(const QString &path, int tailParts = 2);

// "Drawing.psd" -> "drawing.psd": a rename that case-insensitive disks (Windows, most Macs) can't see.
bool isCaseOnlyRename(const QString &from, const QString &to);

// Groups of paths that differ only by letter case, e.g. {"Art/Logo.png", "art/logo.png"}.
// On a case-insensitive disk only one of each group can exist.
QList<QStringList> caseOnlyCollisions(const QStringList &paths);

// True when a path limit applies (limit > 0) and the native path doesn't fit in it.
bool exceedsPathLimit(const QString &absolutePath, int limit);

// True if `path` is `folder` itself or somewhere inside it.
bool isSameOrInside(const QString &path, const QString &folder);

} // namespace gitease::core::PathUtils
