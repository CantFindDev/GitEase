#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

namespace gitease::core {

// Plain-language category shown to the user for one changed file.
enum class ChangeKind {
    New,
    Modified,
    Deleted,
    Renamed,
    Conflicted, // "Two people changed the same file"
    LeftOut,    ///< not a change: a file or folder .gitignore leaves out, listed only when asked for
};

struct FileChange {
    QString path;         // repo-relative, '/' separators
    QString originalPath; // previous path for renames, otherwise empty
    ChangeKind kind = ChangeKind::Modified;
    char indexCode = '.'; // raw porcelain X code, kept for later phases
    char worktreeCode = '.'; // raw porcelain Y code

    bool operator==(const FileChange &) const = default;
};

} // namespace gitease::core

Q_DECLARE_METATYPE(gitease::core::FileChange)
