#pragma once

#include "core/model/Timeline.h"
#include "core/notes/Notes.h"

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>

namespace gitease::core {

// What the Timeline rail is built from (docs/ui/04 §6). Everything here is already known to the
// backend; the rail only arranges it.
struct RailInput {
    int changedFileCount = 0;
    int toDecide = 0;             // files that need a decision
    Timeline history;             // the current version's history, newest first, kept work included
    /// Put-aside rows are drawn only while the Put aside section is open, to show where work was
    /// put aside; the rest of the time the timeline is history only.
    bool showPutAside = false;
    /// Snapshots online that this version hasn't got yet, newest first; drawn in the timeline
    /// where they will be after Sync (see orderAfterSync).
    QList<Snapshot> incoming;
    /// Notes people left, by the snapshot they are about.
    NotesBySnapshot notes;
    /// The one snapshot whose notes are listed under it; every other card shows only a count.
    QString notesOpenFor;
};

// One row of the rail, in the order it is drawn.
struct RailRow {
    enum class Kind {
        ChangedFiles, // the pinned card on top, always first
        Snapshot,     // one saved snapshot
        PutAside,     // work put aside or kept in a backup, drawn in the kept-work colour
        IncomingSnapshot, ///< one snapshot online that this computer hasn't got yet
        Note,             ///< a note under the snapshot it is about, drawn as a message card
    };

    Kind kind = Kind::Snapshot;
    int timelineRow = -1;         // the row in RailInput::history this came from; -1 for the card
    /// IncomingSnapshot: the index in RailInput::incoming; -1 for every other kind.
    int incomingIndex = -1;
    QDateTime when;
    /// Snapshot, IncomingSnapshot: the lane starts or ends at this row's node. A run is every
    /// snapshot between two pieces of kept work; each card names its own author.
    bool firstInRun = false;
    bool lastInRun = false;
    /// Snapshot: where the project folder is. A hidden note snapshot on top hands this to the
    /// snapshot it sits on, whose files the folder holds.
    bool here = false;
    /// Snapshot: how many notes it has, and whether they are listed under it (the card's arrow).
    int noteCount = 0;
    bool notesOpen = false;
    /// Note: the snapshot it is about and its place in that snapshot's list of notes.
    QString noteSnapshot;
    int noteIndex = -1;
    /// Note: the version's lane carries on through this row, to the next note or the next snapshot.
    bool laneThrough = false;

    bool operator==(const RailRow &) const = default;
};

/// One place in the timeline: a row of the history or a snapshot online not got yet.
struct RailSlot {
    int historyRow = -1;    ///< index in Timeline::rows, or -1
    int incomingIndex = -1; ///< index in the incoming list, or -1

    bool operator==(const RailSlot &) const = default;
};

// The history with the incoming snapshots placed where they will be after Sync, newest first, so
// the timeline never reorders when Sync runs: snapshots not uploaded yet stay on top (Sync replays
// them on top of what came in, or merges them in, which lists them first as well), then the
// incoming ones in the server's order, then everything both sides already have. Put-aside rows
// right above the first shared snapshot belong to it and stay with it. Pure.
QList<RailSlot> orderAfterSync(const Timeline &history, int incomingCount);

// Builds the rows the Timeline rail shows (docs/ui/04 §6):
//  1. the Changed files card, always first, even with nothing changed;
//  2. then the history with the incoming snapshots in it (orderAfterSync), one row per snapshot;
//     the lane runs unbroken except where kept work sits in between;
//  3. kept work appears where the timeline has it, only while showPutAside is on;
//  4. notes follow their snapshot only for notesOpenFor, and snapshots that only carry a note are
//     left out.
// Pure: no widgets and no I/O, tested in tst_raillayout.
QList<RailRow> buildRail(const RailInput &input);

} // namespace gitease::core
