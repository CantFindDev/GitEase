#pragma once

#include "core/model/Snapshot.h"

#include <QList>
#include <QString>

namespace gitease::core {

// One version's column in the timeline. Rows count from 0 = newest snapshot.
struct TimelineLane {
    QString name;          // version name, or a name recovered from a merge description
    bool fromVersion = false; // true if a version (branch) with this name still exists
    bool isCurrent = false;
    int column = 0;
    int colorIndex = 0;
    int topRow = 0;        // newest row the lane's line reaches (a snapshot or an arrow)
    int bottomRow = 0;     // oldest row the lane's line reaches
    int tipRow = -1;       // row of the version's latest snapshot, if it has one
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

struct TimelineRow {
    Snapshot snapshot;
    int lane = 0;
    bool notUploaded = false;
};

struct Timeline {
    QList<TimelineRow> rows;   // newest first
    QList<TimelineLane> lanes;
    QList<TimelineArrow> arrows;
    int columnCount = 0;

    bool isEmpty() const { return rows.isEmpty(); }
};

} // namespace gitease::core
