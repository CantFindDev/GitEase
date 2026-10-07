#pragma once

#include "core/model/PutAsideEntry.h"
#include "core/model/Snapshot.h"

#include <QList>
#include <QString>

namespace gitease::core {

// One version's column in the timeline. Rows count from 0 = newest.
struct TimelineLane {
    QString name;          // version name, or a name recovered from a merge description
    bool fromVersion = false; // true if a version (branch) with this name still exists
    bool nameKnown = true;    // false for "Earlier version" (no merge description to name it)
    bool isCurrent = false;
    /// All versions only: the online copy of the version `name`, which went another way.
    bool online = false;
    int column = 0;
    int colorIndex = 0;       // stable per version name, see versionColors()
    int topRow = -1;       // newest row the lane's line reaches (a snapshot, kept work or an arrow)
    int bottomRow = -1;    // oldest row the lane's line reaches
    int tipRow = -1;       // row of the version's latest visible snapshot, if any
};

struct TimelineArrow {
    enum class Kind {
        Started,   // a new version started from `fromLane` (0 -> 0)
        BroughtIn, // `fromLane`'s changes were brought into `toLane` (0 <- 0)
    };

    Kind kind = Kind::Started;
    int row = 0;
    int fromLane = 0;
    int toLane = 0;

    bool operator==(const TimelineArrow &) const = default;
};

/// All versions only: a version with no snapshot of its own, ending on `row`, which another
/// version's lane holds (two versions on the same snapshot).
struct TimelineMark {
    QString name;
    int row = -1;
    int colorIndex = 0;
    bool isCurrent = false;
};

struct TimelineRow {
    Snapshot snapshot;         // for kept work: id and time of the kept commit
    int lane = 0;
    bool notUploaded = false;
    /// All versions only: online, on `origin/<version>`, and not on this computer yet.
    bool notGotYet = false;
    bool isKept = false;       // unsaved work put aside, or a safety backup (drawn red)
    PutAsideEntry kept;
    QString cameFrom;          // history of one version: the version this snapshot was made in, if another
    int cameFromColor = 0;
};

// Snapshots that bring another version in are not shown as rows; their "brought in" arrow is drawn
// from the snapshot that came in instead, so the timeline never fills up with merge messages.
struct Timeline {
    QList<TimelineRow> rows;   // newest first
    QList<TimelineLane> lanes;
    QList<TimelineArrow> arrows;
    QList<TimelineMark> marks;
    int columnCount = 0;
    int headRow = -1;          // where the project folder is right now
    /// History of one version only: snapshots its online copy has and this computer has not got
    /// yet, newest first, merge snapshots left out. Empty in "All versions" and when not online.
    QList<Snapshot> incoming;

    bool isEmpty() const { return rows.isEmpty(); }
};

} // namespace gitease::core
