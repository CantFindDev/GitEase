#pragma once

#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"

#include <QList>
#include <QString>

namespace gitease::core {

// What bringing another version into the current one would do.
struct BringInPreview {
    QString version;
    QList<Snapshot> snapshots;  // snapshots that would come in, newest first
    QList<FileChange> files;    // files they changed
    bool alreadyIncluded = false; // nothing new to bring in
    bool fastForward = false;     // the current version simply moves ahead; no extra snapshot is made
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
