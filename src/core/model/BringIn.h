#pragma once

#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"

#include <QList>
#include <QString>

namespace gitease::core {

// How another version comes into the current one.
enum class BringInWay {
    MoveAhead, // the current version has nothing of its own since they split: it simply moves ahead
    PutOnTop,  // its own snapshots are on this computer only: they go after the incoming ones
    Join,      // some of its own snapshots are uploaded or in another version: one "Brought in" snapshot
};

/// Which way bringing in works, from what each side has of its own since they split (`incoming`,
/// `own`), how many of the current version's own are nowhere else yet, neither online nor in another
/// version (`ownUnshared`), and how many of them joined versions themselves (`ownJoins`). Putting
/// snapshots on top makes new copies of them, which is only safe while nobody else has them.
inline BringInWay chooseBringInWay(int incoming, int own, int ownUnshared, int ownJoins)
{
    if (incoming == 0 || own == 0)
        return BringInWay::MoveAhead;
    return ownUnshared == own && ownJoins == 0 ? BringInWay::PutOnTop : BringInWay::Join;
}

// What bringing another version into the current one would do.
struct BringInPreview {
    QString version;
    QList<Snapshot> snapshots;  // snapshots that would come in, newest first
    QList<FileChange> files;    // files they changed
    bool alreadyIncluded = false; // nothing new to bring in
    bool fastForward = false;     // the current version simply moves ahead; no extra snapshot is made
    BringInWay way = BringInWay::Join;
};

// What to keep for a file that both sides changed.
enum class ConflictChoice {
    Mine,          // the version you had
    Theirs,        // the incoming version (the other version, or your put-aside work)
    Both,          // text files: keep both sides' lines
    EditedByHand,  // the user fixed the file in an editor
    BothFiles,     // keep yours under the name, and theirs next to it as a copy ("cover (online copy).psd")
};

// Both sides of a file two sides changed, for combining it line by line.
struct ConflictFile {
    QString path;
    QByteArray base;         // before either change (empty if both added the file)
    QByteArray yours;
    QByteArray theirs;
    bool yoursDeleted = false;
    bool theirsDeleted = false;
    bool binary = false;     // images, documents, ...: only whole-file choices make sense
    QByteArray diff3;        // `git merge-file --diff3` output; parse with MergeDocument (text files only)
};

} // namespace gitease::core
