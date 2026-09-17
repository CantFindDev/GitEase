#include "core/history/VersionCards.h"

#include "core/history/TimelineLayout.h"

#include <QHash>

#include <algorithm>
#include <climits>

namespace gitease::core {

QList<VersionCard> buildVersionCards(const Timeline &timeline, const QList<VersionInfo> &versions)
{
    QList<VersionCard> cards;
    QHash<QString, int> cardOfName;     // existing versions by name
    QHash<QString, int> cardOfGoneName; // deleted versions by name
    QList<int> cardOfLane(timeline.lanes.size(), -1);

    QStringList names;
    for (const VersionInfo &version : versions)
        names.append(version.name);
    const QHash<QString, int> colors = versionColors(names);

    const auto cardFor = [&](const QString &name, bool exists) {
        QHash<QString, int> &index = exists ? cardOfName : cardOfGoneName;
        auto it = index.constFind(name);
        if (it != index.cend())
            return it.value();
        VersionCard card;
        card.name = name;
        card.exists = exists;
        card.colorIndex = exists ? colors.value(name, kTimelineGoneColor) : kTimelineGoneColor;
        cards.append(card);
        index.insert(name, int(cards.size()) - 1);
        return int(cards.size()) - 1;
    };

    for (const VersionInfo &version : versions) {
        VersionCard &card = cards[cardFor(version.name, true)];
        card.isCurrent = version.isCurrent;
        card.notInCurrent = version.notInCurrent;
        card.mergedIntoCurrent = version.isMergedIntoCurrent;
    }
    for (int lane = 0; lane < timeline.lanes.size(); ++lane) {
        const TimelineLane &info = timeline.lanes[lane];
        if (info.bottomRow < 0 || !info.nameKnown)
            continue; // nothing visible, or snapshots GitEase can't name
        // Snapshots named after a version that still exists belong to that version's card, even when
        // they are only reachable through a merge (its line moved on since).
        cardOfLane[lane] = cardFor(info.name, info.fromVersion || cardOfName.contains(info.name));
    }
    for (int row = 0; row < timeline.rows.size(); ++row) {
        const int card = cardOfLane.value(timeline.rows[row].lane, -1);
        if (card >= 0)
            cards[card].rows.append(row);
    }

    QHash<QString, int> rowOfSnapshot;
    for (int row = 0; row < timeline.rows.size(); ++row) {
        if (!timeline.rows[row].isKept)
            rowOfSnapshot.insert(timeline.rows[row].snapshot.id, row);
    }
    for (const TimelineArrow &arrow : timeline.arrows) {
        const int from = cardOfLane.value(arrow.fromLane, -1);
        const int to = cardOfLane.value(arrow.toLane, -1);
        if (arrow.kind == TimelineArrow::Kind::Started && to >= 0) {
            VersionCard &card = cards[to];
            card.startedFrom = timeline.lanes[arrow.fromLane].name;
            const TimelineRow &first = timeline.rows[arrow.row];
            if (!first.snapshot.parents.isEmpty()) {
                const int parentRow = rowOfSnapshot.value(first.snapshot.parents.first(), -1);
                if (parentRow >= 0) {
                    card.startedAtSubject = timeline.rows[parentRow].snapshot.subject;
                    card.startedAt = timeline.rows[parentRow].snapshot.when;
                }
            }
        } else if (arrow.kind == TimelineArrow::Kind::BroughtIn && from >= 0 && to >= 0 && from != to) {
            const QString &target = cards[to].name;
            if (!cards[from].broughtInto.contains(target))
                cards[from].broughtInto.append(target);
        }
    }

    const auto rank = [](const VersionCard &card) { return card.isCurrent ? 0 : card.exists ? 1 : 2; };
    std::stable_sort(cards.begin(), cards.end(), [&rank](const VersionCard &a, const VersionCard &b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        const int newestA = a.rows.isEmpty() ? INT_MAX : a.rows.first();
        const int newestB = b.rows.isEmpty() ? INT_MAX : b.rows.first();
        return newestA < newestB;
    });
    return cards;
}

} // namespace gitease::core
