#include "core/history/TimelineLayout.h"
#include "core/i18n/Localization.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <climits>

namespace gitease::core {
namespace {

bool isMainName(const QString &name)
{
    static const QStringList mainNames{QStringLiteral("main"), QStringLiteral("master"), QStringLiteral("trunk"),
                                       QStringLiteral("develop")};
    return mainNames.contains(name, Qt::CaseInsensitive);
}

// "Merge branch 'cover-ideas' into main" -> "cover-ideas"; also GitEase's own "Brought in cover-ideas".
QString versionNameFromMerge(const QString &subject)
{
    static const QRegularExpression patterns[] = {
        QRegularExpression(QStringLiteral(R"(^Merge branch '([^']+)')")),
        QRegularExpression(QStringLiteral(R"(^Merge remote-tracking branch '(?:[^/']+/)?([^']+)')")),
        QRegularExpression(QStringLiteral(R"(^Merge pull request #\d+ from [^/\s]+/(\S+))")),
        QRegularExpression(QStringLiteral(R"(^Brought in (\S+))")),
    };
    for (const QRegularExpression &pattern : patterns) {
        const QRegularExpressionMatch match = pattern.match(subject);
        if (match.hasMatch())
            return match.captured(1);
    }
    return {};
}

// FNV-1a: the same number for a name on every run and every computer (unlike qHash).
quint32 stableHash(const QString &text)
{
    quint32 hash = 2166136261u;
    for (const QChar c : text) {
        hash ^= c.unicode();
        hash *= 16777619u;
    }
    return hash;
}

class Builder {
public:
    Builder(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions, const QString &currentVersion,
            const QString &headId)
        : m_currentVersion(currentVersion)
    {
        QStringList names;
        for (const VersionTip &tip : versions)
            names.append(tip.name);
        m_colors = versionColors(names);
        m_timeline.rows.reserve(snapshots.size());
        for (const Snapshot &snapshot : snapshots) {
            m_rowOf.insert(snapshot.id, int(m_timeline.rows.size()));
            TimelineRow row;
            row.snapshot = snapshot;
            row.lane = -1;
            m_timeline.rows.append(row);
        }
        m_timeline.headRow = m_rowOf.value(headId, -1);
    }

    // Claims the unclaimed snapshots from `startRow` back along first parents into a new lane.
    void claim(int startRow, const QString &name, bool fromVersion)
    {
        const int lane = int(m_timeline.lanes.size());
        TimelineLane info;
        info.name = name;
        info.fromVersion = fromVersion;
        info.isCurrent = fromVersion && name == m_currentVersion;
        info.colorIndex = m_colors.value(name, kTimelineGoneColor);
        info.tipRow = startRow;
        m_timeline.lanes.append(info);

        int row = startRow;
        int oldest = startRow;
        while (row >= 0 && m_timeline.rows[row].lane < 0) {
            m_timeline.rows[row].lane = lane;
            oldest = row;
            row = firstParentRow(row);
        }
        if (row >= 0) // continued from a snapshot that belongs to another lane
            m_timeline.arrows.append({TimelineArrow::Kind::Started, oldest, m_timeline.rows[row].lane, lane});
    }

    void claimVersions(QList<VersionTip> versions)
    {
        // main/master first (so the shared history stays on its lane even while working on another
        // version), then the current version, then the most recently changed.
        std::stable_sort(versions.begin(), versions.end(), [this](const VersionTip &a, const VersionTip &b) {
            const auto rank = [this](const VersionTip &tip) {
                if (isMainName(tip.name))
                    return 0;
                return tip.name == m_currentVersion ? 1 : 2;
            };
            if (rank(a) != rank(b))
                return rank(a) < rank(b);
            return m_rowOf.value(a.snapshotId, INT_MAX) < m_rowOf.value(b.snapshotId, INT_MAX);
        });
        for (const VersionTip &tip : std::as_const(versions)) {
            const int row = m_rowOf.value(tip.snapshotId, -1);
            if (row < 0)
                continue;
            if (m_timeline.rows[row].lane < 0)
                claim(row, tip.name, true);
            else if (m_timeline.lanes[m_timeline.rows[row].lane].name != tip.name)
                m_timeline.marks.append({tip.name, row, m_colors.value(tip.name, kTimelineGoneColor), tip.name == m_currentVersion});
        }
    }

    void claimLeftovers()
    {
        // Snapshots only reachable through a merge: their version was deleted after merging.
        QHash<QString, QString> nameFromMerge;
        for (const TimelineRow &row : std::as_const(m_timeline.rows)) {
            const QString name = versionNameFromMerge(row.snapshot.subject);
            for (qsizetype p = 1; p < row.snapshot.parents.size(); ++p)
                nameFromMerge.insert(row.snapshot.parents[p], name);
        }
        for (int row = 0; row < m_timeline.rows.size(); ++row) {
            if (m_timeline.rows[row].lane >= 0)
                continue;
            QString name = nameFromMerge.value(m_timeline.rows[row].snapshot.id);
            const bool known = !name.isEmpty();
            if (!known)
                name = L(QStringLiteral("timeline.earlierVersion"));
            claim(row, name, false);
            m_timeline.lanes.last().nameKnown = known;
        }
    }

    void addMergeArrows()
    {
        for (int row = 0; row < m_timeline.rows.size(); ++row) {
            const TimelineRow &current = m_timeline.rows[row];
            for (qsizetype p = 1; p < current.snapshot.parents.size(); ++p) {
                const int parentRow = m_rowOf.value(current.snapshot.parents[p], -1);
                if (parentRow < 0)
                    continue;
                const int fromLane = m_timeline.rows[parentRow].lane;
                // Drawn at the snapshot that came in: the merge row itself is hidden below.
                if (fromLane != current.lane)
                    m_timeline.arrows.append({TimelineArrow::Kind::BroughtIn, parentRow, fromLane, current.lane});
            }
        }
    }

    void hideMerges()
    {
        const QList<TimelineRow> &rows = m_timeline.rows;
        const int count = int(rows.size());
        QList<int> newIndex(count, -1);
        int next = 0;
        for (int row = 0; row < count; ++row) {
            if (!rows[row].snapshot.isMerge())
                newIndex[row] = next++;
        }
        if (next == count)
            return;

        // A hidden row stands in for the nearest visible snapshot further down its own lane.
        const auto visibleOlderInLane = [&](int row) {
            const int lane = row >= 0 ? rows[row].lane : -1;
            while (row >= 0 && newIndex[row] < 0) {
                row = firstParentRow(row);
                if (row >= 0 && rows[row].lane != lane)
                    return -1;
            }
            return row >= 0 ? newIndex[row] : -1;
        };
        const auto visibleNewerInLane = [&](int row) {
            for (int candidate = row - 1; candidate >= 0; --candidate) {
                if (rows[candidate].lane == rows[row].lane && newIndex[candidate] >= 0)
                    return newIndex[candidate];
            }
            return -1;
        };

        QList<TimelineArrow> arrows;
        for (TimelineArrow arrow : std::as_const(m_timeline.arrows)) {
            const int mapped = newIndex[arrow.row] >= 0 ? newIndex[arrow.row]
                             : arrow.kind == TimelineArrow::Kind::BroughtIn ? visibleOlderInLane(arrow.row)
                                                                           : visibleNewerInLane(arrow.row);
            if (mapped < 0)
                continue;
            arrow.row = mapped;
            if (!arrows.contains(arrow))
                arrows.append(arrow);
        }
        m_timeline.arrows = arrows;

        for (TimelineLane &lane : m_timeline.lanes)
            lane.tipRow = lane.tipRow < 0 ? -1 : visibleOlderInLane(lane.tipRow);
        m_timeline.headRow = m_timeline.headRow < 0 ? -1 : visibleOlderInLane(m_timeline.headRow);
        for (TimelineMark &mark : m_timeline.marks)
            mark.row = visibleOlderInLane(mark.row);
        m_timeline.marks.removeIf([](const TimelineMark &mark) { return mark.row < 0; });

        QList<TimelineRow> kept;
        kept.reserve(next);
        for (int row = 0; row < count; ++row) {
            if (newIndex[row] >= 0)
                kept.append(rows[row]);
        }
        replaceRows(std::move(kept));
    }

    void insertKept(const QList<PutAsideEntry> &entries)
    {
        struct Placement {
            int before;
            int lane;
            PutAsideEntry entry;
        };
        QList<Placement> placements;
        const QList<TimelineRow> &rows = m_timeline.rows;
        for (const PutAsideEntry &entry : entries) { // newest first
            const int base = entry.canBringBack() ? m_rowOf.value(entry.baseId, -1) : -1;
            if (base < 0)
                continue;
            // At its time among the snapshots, but always above the snapshot it was based on.
            int before = base;
            for (int row = 0; row < base; ++row) {
                if (!rows[row].isKept && rows[row].snapshot.when < entry.when) {
                    before = row;
                    break;
                }
            }
            placements.append({before, rows[base].lane, entry});
        }
        if (placements.isEmpty())
            return;

        QList<int> newIndex(rows.size(), -1);
        QList<TimelineRow> merged;
        for (int row = 0; row < rows.size(); ++row) {
            for (const Placement &placement : std::as_const(placements)) {
                if (placement.before != row)
                    continue;
                TimelineRow keptRow;
                keptRow.isKept = true;
                keptRow.kept = placement.entry;
                keptRow.lane = placement.lane;
                keptRow.snapshot.id = placement.entry.id;
                keptRow.snapshot.when = placement.entry.when;
                merged.append(keptRow);
            }
            newIndex[row] = int(merged.size());
            merged.append(rows[row]);
        }

        for (TimelineArrow &arrow : m_timeline.arrows)
            arrow.row = newIndex[arrow.row];
        for (TimelineLane &lane : m_timeline.lanes)
            lane.tipRow = lane.tipRow < 0 ? -1 : newIndex[lane.tipRow];
        m_timeline.headRow = m_timeline.headRow < 0 ? -1 : newIndex[m_timeline.headRow];
        for (TimelineMark &mark : m_timeline.marks)
            mark.row = newIndex[mark.row];
        replaceRows(std::move(merged));
    }

    void computeSpans()
    {
        // A lane's line runs through all its rows and reaches every arrow that leaves or enters it.
        for (TimelineLane &lane : m_timeline.lanes) {
            lane.topRow = INT_MAX;
            lane.bottomRow = -1;
        }
        const auto include = [this](int lane, int row) {
            TimelineLane &info = m_timeline.lanes[lane];
            info.topRow = std::min(info.topRow, row);
            info.bottomRow = std::max(info.bottomRow, row);
        };
        for (int row = 0; row < m_timeline.rows.size(); ++row)
            include(m_timeline.rows[row].lane, row);
        for (const TimelineArrow &arrow : std::as_const(m_timeline.arrows)) {
            include(arrow.fromLane, arrow.row);
            include(arrow.toLane, arrow.row);
        }
        for (TimelineLane &lane : m_timeline.lanes) {
            if (lane.bottomRow < 0)
                lane.topRow = -1; // nothing visible (e.g. a lane made only of hidden merges)
        }
    }

    void assignColumns()
    {
        // Greedy interval packing: the current version gets column 0, the rest in claim order.
        QList<int> order;
        for (int i = 0; i < m_timeline.lanes.size(); ++i) {
            if (m_timeline.lanes[i].bottomRow >= 0)
                order.append(i);
        }
        std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
            return m_timeline.lanes[a].isCurrent && !m_timeline.lanes[b].isCurrent;
        });

        QList<QList<std::pair<int, int>>> occupied; // per column: [top, bottom] spans
        for (int laneIndex : std::as_const(order)) {
            TimelineLane &lane = m_timeline.lanes[laneIndex];
            int column = 0;
            for (;; ++column) {
                if (column == occupied.size()) {
                    occupied.append(QList<std::pair<int, int>>());
                    break;
                }
                const bool overlaps = std::any_of(occupied[column].cbegin(), occupied[column].cend(),
                                                  [&](const std::pair<int, int> &span) {
                    // Lines end at their first and last dot, so lanes on neighbouring rows don't touch.
                    return lane.topRow <= span.second && span.first <= lane.bottomRow;
                });
                if (!overlaps)
                    break;
            }
            occupied[column].append({lane.topRow, lane.bottomRow});
            lane.column = column;
        }
        m_timeline.columnCount = int(occupied.size());
    }

    // Snapshots only online: a version's online copy that is ahead of it continues its lane; one
    // that went another way gets a lane of its own in the version's colour, started where they split.
    void claimOnline(const QList<VersionTip> &onlineTips)
    {
        for (const VersionTip &tip : onlineTips) {
            const int start = m_rowOf.value(tip.snapshotId, -1);
            if (start < 0 || m_timeline.rows[start].lane >= 0)
                continue;
            int local = -1;
            for (int lane = 0; lane < m_timeline.lanes.size(); ++lane) {
                if (m_timeline.lanes[lane].fromVersion && m_timeline.lanes[lane].name == tip.name)
                    local = lane;
            }
            int row = start;
            while (row >= 0 && m_timeline.rows[row].lane < 0)
                row = firstParentRow(row);
            if (local >= 0 && row >= 0 && row == m_timeline.lanes[local].tipRow) {
                for (int at = start; at >= 0 && m_timeline.rows[at].lane < 0; at = firstParentRow(at))
                    m_timeline.rows[at].lane = local;
                continue;
            }
            claim(start, tip.name, local >= 0);
            m_timeline.lanes.last().isCurrent = false;
            m_timeline.lanes.last().online = true;
        }
    }

    void markNotGotYet(const QSet<QString> &notGotYet)
    {
        for (TimelineRow &row : m_timeline.rows)
            row.notGotYet = !row.isKept && notGotYet.contains(row.snapshot.id);
    }

    void markNotUploaded(const QSet<QString> &notUploaded)
    {
        for (TimelineRow &row : m_timeline.rows)
            row.notUploaded = !row.isKept && notUploaded.contains(row.snapshot.id);
    }

    Timeline take() { return std::move(m_timeline); }

private:
    int firstParentRow(int row) const
    {
        const QStringList &parents = m_timeline.rows[row].snapshot.parents;
        return parents.isEmpty() ? -1 : m_rowOf.value(parents.first(), -1);
    }

    void replaceRows(QList<TimelineRow> rows)
    {
        m_timeline.rows = std::move(rows);
        m_rowOf.clear();
        for (int row = 0; row < m_timeline.rows.size(); ++row) {
            if (!m_timeline.rows[row].isKept)
                m_rowOf.insert(m_timeline.rows[row].snapshot.id, row);
        }
    }

    QString m_currentVersion;
    QHash<QString, int> m_colors;
    Timeline m_timeline;
    QHash<QString, int> m_rowOf;
};

} // namespace

namespace {

/// Each open project's chosen version colours, by project root.
QHash<QString, QHash<QString, int>> &chosenByRoot()
{
    static QHash<QString, QHash<QString, int>> chosen;
    return chosen;
}

} // namespace

void setChosenVersionColors(const QString &root, const QHash<QString, int> &chosen)
{
    if (chosen.isEmpty())
        chosenByRoot().remove(root);
    else
        chosenByRoot().insert(root, chosen);
}

QHash<QString, int> versionColors(const QStringList &names)
{
    QStringList sorted = names;
    sorted.removeDuplicates();
    std::sort(sorted.begin(), sorted.end());

    QHash<QString, int> chosen;
    for (const QHash<QString, int> &project : std::as_const(chosenByRoot())) {
        for (auto it = project.cbegin(); it != project.cend(); ++it) {
            if (it.value() >= 0 && it.value() < kTimelineGoneColor)
                chosen.insert(it.key(), it.value());
        }
    }

    QHash<QString, int> colors;
    const int choices = kTimelineGoneColor - 1; // colors 1 .. kTimelineGoneColor - 1
    QList<bool> used(kTimelineGoneColor, false);
    for (const QString &name : std::as_const(sorted)) {
        if (chosen.contains(name)) {
            colors.insert(name, chosen.value(name));
            used[chosen.value(name)] = true;
        } else if (isMainName(name)) {
            colors.insert(name, 0);
        }
    }
    for (const QString &name : std::as_const(sorted)) {
        if (colors.contains(name))
            continue;
        const int preferred = int(stableHash(name) % uint(choices)) + 1;
        int color = preferred;
        for (int step = 0; step < choices; ++step) {
            const int candidate = (preferred - 1 + step) % choices + 1;
            if (!used[candidate]) {
                color = candidate;
                break;
            }
        }
        colors.insert(name, color);
        used[color] = true;
    }
    return colors;
}

Timeline buildTimeline(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                       const QString &currentVersion, const QSet<QString> &notUploaded,
                       const QList<PutAsideEntry> &kept, const QString &headId,
                       const QList<VersionTip> &onlineTips, const QSet<QString> &notGotYet)
{
    Builder builder(snapshots, versions, currentVersion, headId);
    builder.claimVersions(versions);
    builder.claimOnline(onlineTips);
    builder.claimLeftovers();
    builder.addMergeArrows();
    builder.hideMerges();
    builder.insertKept(kept);
    builder.computeSpans();
    builder.assignColumns();
    builder.markNotUploaded(notUploaded);
    builder.markNotGotYet(notGotYet);
    return builder.take();
}

Timeline buildVersionHistory(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                             const QString &currentVersion, const QSet<QString> &notUploaded,
                             const QList<PutAsideEntry> &kept, const QString &headId,
                             const QSet<QString> &inHistory)
{
    const Timeline all = buildTimeline(snapshots, versions, currentVersion, notUploaded, kept, headId);

    // The one lane: the current version, or while visiting, whatever the visited snapshot belongs to.
    TimelineLane lane;
    const int headLane = all.headRow >= 0 ? all.rows[all.headRow].lane : -1;
    lane.isCurrent = !currentVersion.isEmpty();
    lane.fromVersion = lane.isCurrent;
    if (lane.isCurrent) {
        QStringList names;
        for (const VersionTip &tip : versions)
            names.append(tip.name);
        lane.name = currentVersion;
        lane.colorIndex = versionColors(names).value(currentVersion, kTimelineGoneColor);
    } else if (headLane >= 0) {
        lane.name = all.lanes[headLane].name;
        lane.colorIndex = all.lanes[headLane].colorIndex;
    }

    Timeline history;
    QList<int> newIndex(all.rows.size(), -1);
    for (int i = 0; i < all.rows.size(); ++i) {
        const TimelineRow &row = all.rows[i];
        if (!inHistory.contains(row.isKept ? row.kept.baseId : row.snapshot.id))
            continue;
        TimelineRow copy = row;
        copy.lane = 0;
        const TimelineLane &from = all.lanes[row.lane];
        if (!row.isKept && from.nameKnown && from.name != lane.name) {
            copy.cameFrom = from.name;
            copy.cameFromColor = from.colorIndex;
        }
        newIndex[i] = int(history.rows.size());
        history.rows.append(copy);
    }
    if (history.rows.isEmpty())
        return {};

    history.headRow = all.headRow >= 0 ? newIndex[all.headRow] : -1;
    lane.topRow = 0;
    lane.bottomRow = int(history.rows.size()) - 1;
    lane.tipRow = lane.isCurrent ? history.headRow : -1;
    history.lanes.append(lane);
    history.columnCount = 1;
    return history;
}

} // namespace gitease::core
