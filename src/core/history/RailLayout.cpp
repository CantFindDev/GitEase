#include "core/history/RailLayout.h"

#include <cstdlib>

namespace gitease::core {

QList<RailRow> buildRail(const RailInput &input)
{
    QList<RailRow> rows;
    RailRow card;
    card.kind = RailRow::Kind::ChangedFiles;
    rows.append(card);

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
    for (int i = 0; i < history.size(); ++i) {
        const TimelineRow &entry = history.at(i);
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
        const bool sameAuthor = header >= 0
            && rows.at(header).email.compare(snapshot.authorEmail, Qt::CaseInsensitive) == 0
            && rows.at(header).author == snapshot.authorName;
        const bool closeInTime = previousWhen.isValid() && snapshot.when.isValid()
            && std::abs(previousWhen.secsTo(snapshot.when)) <= kRailRunGapSeconds;
        if (!sameAuthor || !closeInTime) {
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
        rows.append(row);
        lastSnapshot = int(rows.size()) - 1;
        ++rows[header].runLength;
        previousWhen = snapshot.when;
    }
    closeRun();
    return rows;
}

} // namespace gitease::core
