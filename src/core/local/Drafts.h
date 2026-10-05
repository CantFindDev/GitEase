#pragma once

#include <QString>

namespace gitease::core {

/// The half-written title and description of the next snapshot, kept per project (docs/03).
struct Draft {
    QString title;
    QString description;
    QString tag;           ///< the snapshot tag chosen for it (SnapshotTags id), empty for none
    QString scope;         ///< the part of the project the tag is about, Advanced mode only
    bool breaking = false; ///< marked as a change others have to adapt to, Advanced mode only

    bool isEmpty() const { return title.trimmed().isEmpty() && description.trimmed().isEmpty(); }
};

namespace Drafts {

/// The draft kept in `localFolder` (the project's `.git/gitease`); empty when none or unreadable.
Draft read(const QString &localFolder);
/// Keeps `draft` in `localFolder`, creating it; an empty draft removes the file. Unknown fields survive.
bool write(const QString &localFolder, const Draft &draft);

} // namespace Drafts

} // namespace gitease::core
