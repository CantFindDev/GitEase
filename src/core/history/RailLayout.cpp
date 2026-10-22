#include "core/history/RailLayout.h"

namespace gitease::core {

QList<RailSlot> orderAfterSync(const Timeline &history, int incomingCount)
{
    const QList<TimelineRow> &rows = history.rows;
    int insertAt = int(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const TimelineRow &entry = rows.at(i);
        if (!entry.isKept && !entry.notUploaded) {
            insertAt = i;
            break;
        }
    }
    while (insertAt > 0 && insertAt < rows.size() && rows.at(insertAt - 1).isKept)
        --insertAt;

    QList<RailSlot> order;
    order.reserve(rows.size() + incomingCount);
    for (int i = 0; i < insertAt; ++i)
        order.append({i, -1});
    for (int i = 0; i < incomingCount; ++i)
        order.append({-1, i});
    for (int i = insertAt; i < rows.size(); ++i)
        order.append({i, -1});
    return order;
}

QList<RailRow> buildRail(const RailInput &input)
{
    QList<RailRow> rows;
    RailRow card;
    card.kind = RailRow::Kind::ChangedFiles;
    rows.append(card);

    int lastSnapshot = -1; // index in `rows` of the run's last snapshot, -1 when no run is open
    const auto closeRun = [&rows, &lastSnapshot] {
        if (lastSnapshot >= 0)
            rows[lastSnapshot].lastInRun = true;
        lastSnapshot = -1;
    };

    const QList<TimelineRow> &history = input.history.rows;
    bool hereWaiting = false;
    for (const RailSlot &slot : orderAfterSync(input.history, int(input.incoming.size()))) {
        if (slot.incomingIndex >= 0) {
            const Snapshot &snapshot = input.incoming.at(slot.incomingIndex);
            if (isNoteSnapshot(snapshot))
                continue;
            RailRow row;
            row.kind = RailRow::Kind::IncomingSnapshot;
            row.incomingIndex = slot.incomingIndex;
            row.when = snapshot.when;
            row.firstInRun = lastSnapshot < 0;
            rows.append(row);
            lastSnapshot = int(rows.size()) - 1;
            continue;
        }

        const int i = slot.historyRow;
        const TimelineRow &entry = history.at(i);
        if (!entry.isKept && isNoteSnapshot(entry.snapshot)) {
            hereWaiting = hereWaiting || i == input.history.headRow;
            continue;
        }
        if (entry.isKept) {
            if (!input.showPutAside)
                continue;
            closeRun(); // kept work interrupts the lane
            RailRow kept;
            kept.kind = RailRow::Kind::PutAside;
            kept.timelineRow = i;
            kept.when = entry.kept.when;
            rows.append(kept);
            continue;
        }

        const Snapshot &snapshot = entry.snapshot;
        RailRow row;
        row.kind = RailRow::Kind::Snapshot;
        row.timelineRow = i;
        row.when = snapshot.when;
        row.firstInRun = lastSnapshot < 0;
        row.here = i == input.history.headRow || hereWaiting;
        hereWaiting = false;
        const QList<Note> notes = input.notes.value(snapshot.id);
        row.noteCount = int(notes.size());
        row.notesOpen = row.noteCount > 0 && snapshot.id == input.notesOpenFor;
        rows.append(row);
        lastSnapshot = int(rows.size()) - 1;

        for (int n = 0; row.notesOpen && n < notes.size(); ++n) {
            RailRow note;
            note.kind = RailRow::Kind::Note;
            note.timelineRow = i;
            note.noteSnapshot = snapshot.id;
            note.noteIndex = n;
            note.when = notes.at(n).when;
            rows.append(note);
        }
    }
    closeRun();

    int parent = -1;
    for (int i = 0; i < rows.size(); ++i) {
        if (rows.at(i).kind == RailRow::Kind::Snapshot)
            parent = i;
        else if (rows.at(i).kind == RailRow::Kind::Note && parent >= 0)
            rows[i].laneThrough = !rows.at(parent).lastInRun
                || (i + 1 < rows.size() && rows.at(i + 1).kind == RailRow::Kind::Note);
    }
    return rows;
}

} // namespace gitease::core
