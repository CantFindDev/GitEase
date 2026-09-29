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
    bool showPutAside = true;     // the footer switch: put-aside rows shown or hidden
    /// Snapshots online that this version hasn't got yet, newest first ("New online").
    QList<Snapshot> incoming;
    /// Incoming runs opened to show their snapshots, by RailRow::runKey. Runs start closed.
    QSet<QString> expandedIncoming;
    /// Notes people left, by the snapshot they are about; each is listed under its snapshot.
    NotesBySnapshot notes;
    /// Snapshots whose notes the person folded away with the arrow on the snapshot's card.
    QSet<QString> collapsedNotes;
};

// One row of the rail, in the order it is drawn.
struct RailRow {
    enum class Kind {
        ChangedFiles, // the pinned card on top, always first
        AuthorHeader, // "Mat Newman · 3 days ago" above that person's snapshots
        Snapshot,     // one saved snapshot
        PutAside,     // work put aside or kept in a backup, drawn in the kept-work colour
        SectionLabel,     ///< a small heading such as "New online"; read, never picked
        IncomingSummary,  ///< "Ada · 2 snapshots · 1 h ago" online; opens to its snapshots
        IncomingSnapshot, ///< one snapshot online that this computer hasn't got yet
        Note,             ///< a note under the snapshot it is about, drawn as a message card
    };

    Kind kind = Kind::Snapshot;
    int timelineRow = -1;         // the row in RailInput::history this came from; -1 for the card
    /// IncomingSnapshot: the index in RailInput::incoming; -1 for every other kind.
    int incomingIndex = -1;
    /// IncomingSummary and its snapshots: the newest snapshot id of the run, stable across reloads.
    QString runKey;
    /// IncomingSummary: whether its snapshots are listed under it.
    bool expanded = false;
    QString author;               // AuthorHeader: whose run this is
    QString email;
    QDateTime when;               // AuthorHeader: the newest snapshot of the run
    int runLength = 0;            // AuthorHeader: how many snapshots the run has
    bool firstInRun = false;      // Snapshot: the lane starts at this row's node
    bool lastInRun = false;       // Snapshot: the lane ends at this row's node
    /// Snapshot: where the project folder is. A hidden note snapshot on top hands this to the
    /// snapshot it sits on, whose files the folder holds.
    bool here = false;
    /// Snapshot: how many notes it has, and whether they are listed under it (the card's arrow).
    int noteCount = 0;
    bool notesOpen = true;
    /// Note: the snapshot it is about and its place in that snapshot's list of notes.
    QString noteSnapshot;
    int noteIndex = -1;
    /// Note: the version's lane carries on through this row to the next snapshot.
    bool laneThrough = false;

    bool selectable() const { return kind != Kind::AuthorHeader && kind != Kind::SectionLabel; }
};

// Snapshots further apart than this start a new author header, so "Mat, 3 days ago" is never glued
// to "Mat, 2 months ago".
constexpr qint64 kRailRunGapSeconds = 24 * 60 * 60;

// Builds the rows the Timeline rail shows (docs/ui/04 §6):
//  1. the Changed files card, always first, even with nothing changed;
//  1b. "New online" when the online copy has more: a summary per author run, opened on request;
//  2. then the history, newest first. An author header starts a run whenever the author changes,
//     the previous snapshot is more than a day older, or kept work sat in between;
//  3. kept work appears where the timeline has it, unless showPutAside is off;
//  4. notes follow the snapshot they are about, and snapshots that only carry a note are left out.
// Pure: no widgets and no I/O, tested in tst_raillayout.
QList<RailRow> buildRail(const RailInput &input);

} // namespace gitease::core
