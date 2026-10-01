#pragma once

#include "core/model/FileChange.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// GitEase's shared folder in the project (`.gitease/`: notes, later config and tags).
inline constexpr QLatin1StringView kGiteaseFolder{".gitease"};

/// Whether `path` (project-relative, '/' separators) lies inside `.gitease/`.
bool isGiteasePath(const QString &path);

/// What putting `.gitease/` back to the last snapshot takes: changes GitEase did not make itself.
struct GiteaseRepair {
    QStringList restore; ///< paths git puts back from the last snapshot (and removes when not in it)
    QStringList remove;  ///< files git does not know, deleted from the folder
    bool isEmpty() const { return restore.isEmpty() && remove.isEmpty(); }
};

/// Plans the repair from the changed files. `own` and `onDisk` map new files to content hashes:
/// a new file is GitEase's own (kept) only when both hashes match. Conflicted files are left alone.
GiteaseRepair planGiteaseRepair(const QList<FileChange> &files, const QHash<QString, QString> &own,
                                const QHash<QString, QString> &onDisk);

/// The record of files GitEase wrote under `.gitease/` that no snapshot holds yet, in the local folder.
namespace OwnFiles {

/// The content hash the record keeps for a file.
QString hashOf(const QByteArray &content);
/// Path to hash, or nullopt when no record was ever written for this project.
std::optional<QHash<QString, QString>> read(const QString &localFolder);
/// Replaces the record; unknown fields survive.
bool write(const QString &localFolder, const QHash<QString, QString> &files);
/// Adds or updates one file in the record from its current content on disk.
bool remember(const QString &localFolder, const QString &root, const QString &path);

} // namespace OwnFiles

} // namespace gitease::core
