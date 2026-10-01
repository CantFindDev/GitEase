#pragma once

#include "core/model/FileChange.h"

#include <QByteArray>
#include <QList>
#include <QString>

namespace gitease::core {

struct DiffLine {
    enum class Type { Context, Added, Removed };

    Type type = Type::Context;
    QString text;      // without the leading marker and without a trailing '\r'
    int oldNumber = 0; // 0 when the line doesn't exist on that side
    int newNumber = 0;

    bool operator==(const DiffLine &) const = default;
};

struct DiffHunk {
    int oldStart = 0;
    int newStart = 0;
    QString header;    // text after the @@ markers, often the enclosing function or heading
    QList<DiffLine> lines;
};

// What the preview pane should show for one changed file.
struct FileDiff {
    enum class Kind {
        Text,             // hunks
        Image,            // beforeData / afterData (either may be empty for new/deleted files)
        Video,            // beforeFile / afterFile, played rather than decoded
        Model,            // beforeFile / afterFile, a 3D model loaded from disk
        Audio,            // beforeFile / afterFile, decoded into waveforms and played
        Midi,             // beforeFile / afterFile, read into a piano roll
        Binary,           // no preview; sizes only
        TooLarge,         // too big to preview
        LineEndingsOnly,  // only Windows/Mac/Linux line endings changed
        PermissionsOnly,  // only the executable flag changed
        RenameOnly,       // moved/renamed without content changes
        Conflicted,       // handled by the conflict helper
        NoChanges,        // nothing to show (e.g. the file changed back meanwhile)
    };

    Kind kind = Kind::NoChanges;
    FileChange file;
    QList<DiffHunk> hunks;
    QByteArray beforeData;
    QByteArray afterData;  // pictures, and Markdown files, whose text the viewer can render
    qint64 beforeSize = -1; // -1 = doesn't exist on that side
    qint64 afterSize = -1;
    // Video and 3D viewers open a file rather than bytes: the file in the project folder, or a
    // temporary copy of a snapshot's version (core/fs/PreviewFiles). Empty = that side is absent.
    QString beforeFile;
    QString afterFile;

    // Set when the two sides aren't "before/now" (e.g. "Yours" / "Theirs" for a file both sides changed).
    QString beforeLabel;
    QString afterLabel;
    /// One file shown as it is rather than as a change (the File tree): no added-line colouring.
    bool asFile = false;
    /// Git's id for the file's content on the side shown: the snapshot's version, or for the project
    /// folder the version it was last saved as. Empty when that side has none.
    QString objectId;
    /// True when objectId is the last saved version rather than exactly what is shown.
    bool objectIdIsLastSaved = false;
};

} // namespace gitease::core
