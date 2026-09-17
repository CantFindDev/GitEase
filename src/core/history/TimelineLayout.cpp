#include "core/history/TimelineLayout.h"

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

// "Merge branch 'cover-ideas' into main" -> "cover-ideas"
QString versionNameFromMerge(const QString &subject)
{
    static const QRegularExpression patterns[] = {
        QRegularExpression(QStringLiteral(R"(^Merge branch '([^']+)')")),
        QRegularExpression(QStringLiteral(R"(^Merge remote-tracking branch '(?:[^/']+/)?([^']+)')")),
        QRegularExpression(QStringLiteral(R"(^Merge pull request #\d+ from [^/\s]+/(\S+))")),
    };
    for (const QRegularExpression &pattern : patterns) {
        const QRegularExpressionMatch match = pattern.match(subject);
        if (match.hasMatch())
            return match.captured(1);
    }
    return {};
}

int colorFor(const QString &name, bool isCurrentOrMain)
{
    if (isCurrentOrMain)
        return 0;
    return int(qHash(name) % uint(kTimelineColorCount - 1)) + 1;
}

class Builder {
public:
    Builder(const QList<Snapshot> &snapshots, const QString &currentVersion)
        : m_currentVersion(currentVersion)
    {
        m_timeline.rows.reserve(snapshots.size());
        for (const Snapshot &snapshot : snapshots) {
            m_rowOf.insert(snapshot.id, int(m_timeline.rows.size()));
            m_timeline.rows.append({snapshot, -1, false});
        }
    }

    // Claims the unclaimed snapshots from `startRow` back along first parents into a new lane.
    void claim(int startRow, const QString &name, bool fromVersion)
    {
        const int lane = int(m_timeline.lanes.size());
        TimelineLane info;
        info.name = name;
        info.fromVersion = fromVersion;
        info.isCurrent = fromVersion && name == m_currentVersion;
        info.colorIndex = colorFor(name, info.isCurrent || isMainName(name));
        info.tipRow = startRow;
        info.topRow = startRow;
        m_timeline.lanes.append(info);

        int row = startRow;
        int oldest = startRow;
        while (row >= 0 && m_timeline.rows[row].lane < 0) {
            m_timeline.rows[row].lane = lane;
            oldest = row;
            const QStringList &parents = m_timeline.rows[row].snapshot.parents;
            row = parents.isEmpty() ? -1 : m_rowOf.value(parents.first(), -1);
        }
        m_timeline.lanes[lane].bottomRow = oldest;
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
            if (row >= 0 && m_timeline.rows[row].lane < 0)
                claim(row, tip.name, true);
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
            if (name.isEmpty())
                name = QCoreApplication::translate("Timeline", "Earlier version");
            claim(row, name, false);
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
                if (fromLane != current.lane)
                    m_timeline.arrows.append({TimelineArrow::Kind::BroughtIn, row, fromLane, current.lane});
            }
        }
    }

    void extendLanesToArrows()
    {
        // A lane's line must reach every arrow that leaves or enters it.
        for (const TimelineArrow &arrow : std::as_const(m_timeline.arrows)) {
            for (int lane : {arrow.fromLane, arrow.toLane}) {
                TimelineLane &info = m_timeline.lanes[lane];
                info.topRow = std::min(info.topRow, arrow.row);
                info.bottomRow = std::max(info.bottomRow, arrow.row);
            }
        }
    }

    void assignColumns()
    {
        // Greedy interval packing: the current version gets column 0, the rest in claim order.
        QList<int> order;
        for (int i = 0; i < m_timeline.lanes.size(); ++i)
            order.append(i);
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

    void markNotUploaded(const QSet<QString> &notUploaded)
    {
        for (TimelineRow &row : m_timeline.rows)
            row.notUploaded = notUploaded.contains(row.snapshot.id);
    }

    Timeline take() { return std::move(m_timeline); }

private:
    QString m_currentVersion;
    Timeline m_timeline;
    QHash<QString, int> m_rowOf;
};

} // namespace

Timeline buildTimeline(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                       const QString &currentVersion, const QSet<QString> &notUploaded)
{
    Builder builder(snapshots, currentVersion);
    builder.claimVersions(versions);
    builder.claimLeftovers();
    builder.addMergeArrows();
    builder.extendLanesToArrows();
    builder.assignColumns();
    builder.markNotUploaded(notUploaded);
    return builder.take();
}

} // namespace gitease::core
