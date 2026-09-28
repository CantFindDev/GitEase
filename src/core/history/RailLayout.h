#pragma once

#include "core/model/Timeline.h"

#include <QDateTime>
#include <QList>
#include <QString>

namespace gitease::core {

// What the Timeline rail is built from (docs/ui/04 §6). Everything here is already known to the
// backend; the rail only arranges it.
struct RailInput {
    int changedFileCount = 0;
    int toDecide = 0;             // files that need a decision
    Timeline history;             // the current version's history, newest first, kept work included
    bool showPutAside = true;     // the footer switch: put-aside rows shown or hidden
};

// One row of the rail, in the order it is drawn.
struct RailRow {
    enum class Kind {
        ChangedFiles, // the pinned card on top, always first
        AuthorHeader, // "Mat Newman · 3 days ago" above that person's snapshots
        Snapshot,     // one saved snapshot
        PutAside,     // work put aside or kept in a backup, drawn in the kept-work colour
    };

    Kind kind = Kind::Snapshot;
    int timelineRow = -1;         // the row in RailInput::history this came from; -1 for the card
    QString author;               // AuthorHeader: whose run this is
    QString email;
    QDateTime when;               // AuthorHeader: the newest snapshot of the run
    int runLength = 0;            // AuthorHeader: how many snapshots the run has
    bool firstInRun = false;      // Snapshot: the lane starts at this row's node
    bool lastInRun = false;       // Snapshot: the lane ends at this row's node

    bool selectable() const { return kind != Kind::AuthorHeader; }
};

// Snapshots further apart than this start a new author header, so "Mat, 3 days ago" is never glued
// to "Mat, 2 months ago".
constexpr qint64 kRailRunGapSeconds = 24 * 60 * 60;

// Builds the rows the Timeline rail shows (docs/ui/04 §6):
//  1. the Changed files card, always first, even with nothing changed;
//  2. then the history, newest first. An author header starts a run whenever the author changes,
//     the previous snapshot is more than a day older, or kept work sat in between;
//  3. kept work appears where the timeline has it, unless showPutAside is off.
// Pure: no widgets and no I/O, tested in tst_raillayout.
QList<RailRow> buildRail(const RailInput &input);

} // namespace gitease::core
