#pragma once

#include "core/model/FileChange.h"

#include <QList>
#include <QString>

#include <algorithm>

namespace gitease::core {

/// What the rail can select (docs/ui/03 §4). Pure data, so tests and the agent layer can use it.
struct RailItem {
    enum class Kind { ChangedFiles, Incoming, PutAside, Snapshot, Section };
    Kind kind = Kind::ChangedFiles;
    QString id; ///< snapshot id, put-aside ref, or section name; empty for Changed files

    bool operator==(const RailItem &) const = default;
};

/// What the Inspector shows: a file, and which side of history it comes from.
struct FileSelection {
    enum class Context { WorkingCopy, Snapshot, PutAside, Incoming };
    Context context = Context::WorkingCopy;
    QString contextId; ///< snapshot id or put-aside ref; empty for the project folder
    QString path;      ///< repository-relative

    bool operator==(const FileSelection &) const = default;
};

/// The file to keep selected after moving to an item that lists `files`: `previous` when that item
/// has it too (comparing one file across versions is what an artist moving between them wants),
/// otherwise empty, and the screen picks its own first file.
inline QString keptFileSelection(const QString &previous, const QList<FileChange> &files)
{
    if (previous.isEmpty())
        return {};
    const bool listed = std::any_of(files.cbegin(), files.cend(), [&previous](const FileChange &file) { return file.path == previous; });
    return listed ? previous : QString();
}

} // namespace gitease::core
