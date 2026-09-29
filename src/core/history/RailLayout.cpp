#include "core/history/RailLayout.h"

#include <cstdlib>

namespace gitease::core {
namespace {

/// Whether `snapshot` continues a run started by `author` <`email`> whose last snapshot was `previousWhen`.
bool continuesRun(const QString &author, const QString &email, const QDateTime &previousWhen, const Snapshot &snapshot)
{
    return email.compare(snapshot.authorEmail, Qt::CaseInsensitive) == 0 && author == snapshot.authorName
        && previousWhen.isValid() && snapshot.when.isValid()
        && std::abs(previousWhen.secsTo(snapshot.when)) <= kRailRunGapSeconds;
}

/// Appends the "New online" section: a label, then one summary per author run with its snapshots
/// under it when that run is opened.
void appendIncoming(QList<RailRow> &rows, const RailInput &input)
{
    if (input.incoming.isEmpty())
        return;
    RailRow label;
    label.kind = RailRow::Kind::SectionLabel;
    label.runKey = QStringLiteral("incoming");
    rows.append(label);

    int summary = -1;
    QDateTime previousWhen;
    for (int i = 0; i < input.incoming.size(); ++i) {
        const Snapshot &snapshot = input.incoming.at(i);
        if (summary < 0 || !continuesRun(rows.at(summary).author, rows.at(summary).email, previousWhen, snapshot)) {
            RailRow start;
            start.kind = RailRow::Kind::IncomingSummary;
            start.author = snapshot.authorName;
            start.email = snapshot.authorEmail;
            start.when = snapshot.when;
            start.runKey = snapshot.id;
            start.expanded = input.expandedIncoming.contains(snapshot.id);
            rows.append(start);
            summary = int(rows.size()) - 1;
        }
        RailRow &run = rows[summary];
        ++run.runLength;
        previousWhen = snapshot.when;
        if (!run.expanded)
            continue;
        RailRow row;
        row.kind = RailRow::Kind::IncomingSnapshot;
        row.incomingIndex = i;
        row.runKey = run.runKey;
        row.when = snapshot.when;
        rows.append(row);
    }
}

} // namespace

QList<RailRow> buildRail(const RailInput &input)
{
    QList<RailRow> rows;
    RailRow card;
    card.kind = RailRow::Kind::ChangedFiles;
    rows.append(card);
    appendIncoming(rows, input);

    int header = -1;        // index in `rows` of the current run's header, -1 when no run is open
    QDateTime previousWhen; // time of the run's last snapshot, to spot a long gap
    int lastSnapshot = -1;  // index in `rows` of the run's last snapshot
    const auto closeRun = [&rows, &header, &lastSnapshot] {
        if (lastSnapshot >= 0)
            rows[lastSnapshot].lastInRun = true;
        header = -1;
        lastSnapshot = -1;
    };

    const QList<TimelineRow> &history = input.history.rows;
    bool hereWaiting = false;
    for (int i = 0; i < history.size(); ++i) {
        const TimelineRow &entry = history.at(i);
        if (!entry.isKept && isNoteSnapshot(entry.snapshot)) {
            hereWaiting = hereWaiting || i == input.history.headRow;
            continue;
        }
        if (entry.isKept) {
            closeRun(); // kept work interrupts a run: the snapshots after it get a header again
            if (!input.showPutAside)
                continue;
            RailRow kept;
            kept.kind = RailRow::Kind::PutAside;
            kept.timelineRow = i;
            kept.when = entry.kept.when;
            rows.append(kept);
            continue;
        }

        const Snapshot &snapshot = entry.snapshot;
        if (header < 0 || !continuesRun(rows.at(header).author, rows.at(header).email, previousWhen, snapshot)) {
            closeRun();
            RailRow start;
            start.kind = RailRow::Kind::AuthorHeader;
            start.author = snapshot.authorName;
            start.email = snapshot.authorEmail;
            start.when = snapshot.when;
            rows.append(start);
            header = int(rows.size()) - 1;
        }

        RailRow row;
        row.kind = RailRow::Kind::Snapshot;
        row.timelineRow = i;
        row.when = snapshot.when;
        row.firstInRun = lastSnapshot < 0;
        row.here = i == input.history.headRow || hereWaiting;
        hereWaiting = false;
        const QList<Note> notes = input.notes.value(snapshot.id);
        row.noteCount = int(notes.size());
        row.notesOpen = !input.collapsedNotes.contains(snapshot.id);
        rows.append(row);
        lastSnapshot = int(rows.size()) - 1;
        ++rows[header].runLength;
        previousWhen = snapshot.when;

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
            rows[i].laneThrough = !rows.at(parent).lastInRun;
    }
    return rows;
}

} // namespace gitease::core
