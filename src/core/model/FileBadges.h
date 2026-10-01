#pragma once

#include <QList>
#include <QString>

namespace gitease::core {

/// What is known about one file that earns it a badge after its name.
struct FileFacts {
    int noteCount = 0;
    QString lockOwner;        ///< who reserved it; empty when nobody did
    bool lockIsMine = false;
    bool storedSeparately = false;
};

/// One badge drawn after a file's name, like a badge after a name in a chat app.
struct FileBadge {
    enum class Kind { Notes, Reserved, StoredSeparately };

    Kind kind = Kind::Notes;
    int count = 0;            ///< Notes: how many
    QString person;           ///< Reserved: who has it
    bool mine = false;        ///< Reserved: by you

    bool operator==(const FileBadge &) const = default;
};

/// The badges a file shows after its name, in the one fixed order every file list uses: notes,
/// then stored alongside the project, then reserved, which is always last (its name pill ends the
/// row). New kinds go before reserved. Pure.
QList<FileBadge> badgesFor(const FileFacts &facts);

/// Whether a file's row is drawn faded: someone else reserved it, so it cannot be saved here.
bool looksDecayed(const FileFacts &facts);

} // namespace gitease::core
