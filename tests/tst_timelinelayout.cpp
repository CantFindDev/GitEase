#include "core/history/TimelineLayout.h"

#include <QTest>

using namespace gitease::core;
using Kind = TimelineArrow::Kind;

namespace {

QString id(const QString &name)
{
    return name.leftJustified(40, QLatin1Char('0'));
}

Snapshot snap(const QString &name, const QStringList &parents, const QString &subject = {})
{
    Snapshot snapshot;
    snapshot.id = id(name);
    for (const QString &parent : parents)
        snapshot.parents.append(id(parent));
    snapshot.subject = subject.isEmpty() ? name : subject;
    return snapshot;
}

VersionTip tip(const QString &version, const QString &snapshot)
{
    return {version, id(snapshot)};
}

int laneOf(const Timeline &timeline, const QString &name)
{
    for (int i = 0; i < timeline.lanes.size(); ++i) {
        if (timeline.lanes[i].name == name)
            return i;
    }
    return -1;
}

} // namespace

class TestTimelineLayout : public QObject {
    Q_OBJECT
private slots:
    void straightLineIsOneLane()
    {
        const Timeline timeline = buildTimeline({snap("c3", {"c2"}), snap("c2", {"c1"}), snap("c1", {})},
                                                {tip("main", "c3")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes.size(), 1);
        QCOMPARE(timeline.columnCount, 1);
        QVERIFY(timeline.arrows.isEmpty());
        QVERIFY(timeline.lanes[0].isCurrent);
        QCOMPARE(timeline.lanes[0].topRow, 0);
        QCOMPARE(timeline.lanes[0].bottomRow, 2);
        for (const TimelineRow &row : timeline.rows)
            QCOMPARE(row.lane, 0);
    }

    void versionStartedAndBroughtBack()
    {
        // Newest first: m merges cover-ideas (f1, f2) into main (c1, c2).
        const QList<Snapshot> snapshots{snap("m", {"c2", "f2"}, "Merge branch 'cover-ideas'"), snap("f2", {"f1"}),
                                        snap("c2", {"c1"}), snap("f1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("cover-ideas", "f2"), tip("main", "m")},
                                                QStringLiteral("main"), {});
        const int main = laneOf(timeline, QStringLiteral("main"));
        const int cover = laneOf(timeline, QStringLiteral("cover-ideas"));
        QVERIFY(main >= 0 && cover >= 0);
        QCOMPARE(timeline.lanes[main].column, 0); // current version always on the left
        QCOMPARE(timeline.lanes[cover].column, 1);
        QVERIFY(timeline.lanes[cover].fromVersion);

        QCOMPARE(timeline.rows[0].lane, main);
        QCOMPARE(timeline.rows[1].lane, cover);
        QCOMPARE(timeline.rows[2].lane, main);
        QCOMPARE(timeline.rows[3].lane, cover);
        QCOMPARE(timeline.rows[4].lane, main);

        QCOMPARE(timeline.arrows.size(), 2);
        QVERIFY(timeline.arrows.contains(TimelineArrow{Kind::Started, 3, main, cover}));
        QVERIFY(timeline.arrows.contains(TimelineArrow{Kind::BroughtIn, 0, cover, main}));
        // The side lane's line reaches up to the merge and down to where it started.
        QCOMPARE(timeline.lanes[cover].topRow, 0);
        QCOMPARE(timeline.lanes[cover].bottomRow, 3);
    }

    void deletedVersionIsNamedFromItsMerge()
    {
        const QList<Snapshot> snapshots{snap("m", {"c2", "f1"}, "Merge branch 'cover-ideas' into main"),
                                        snap("f1", {"c1"}), snap("c2", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        const int cover = laneOf(timeline, QStringLiteral("cover-ideas"));
        QVERIFY(cover >= 0);
        QVERIFY(!timeline.lanes[cover].fromVersion);
        QCOMPARE(timeline.rows[1].lane, cover);
    }

    void unnamedLeftoversGetAGenericName()
    {
        const QList<Snapshot> snapshots{snap("m", {"c1", "x1"}, "Combine work"), snap("x1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes.size(), 2);
        QCOMPARE(timeline.lanes[timeline.rows[1].lane].name, QStringLiteral("Earlier version"));
    }

    void shortVersionsAtDifferentTimesShareAColumn()
    {
        const QList<Snapshot> snapshots{
            snap("c6", {"m2"}),
            snap("m2", {"c4", "y1"}, "Merge branch 'y'"), snap("y1", {"c4"}),
            snap("c4", {"m1"}),
            snap("m1", {"c2", "x1"}, "Merge branch 'x'"), snap("x1", {"c2"}),
            snap("c2", {"c1"}), snap("c1", {}),
        };
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "c6")}, QStringLiteral("main"), {});
        const int x = laneOf(timeline, QStringLiteral("x"));
        const int y = laneOf(timeline, QStringLiteral("y"));
        QVERIFY(x >= 0 && y >= 0);
        QCOMPARE(timeline.lanes[x].column, 1);
        QCOMPARE(timeline.lanes[y].column, 1);
        QCOMPARE(timeline.columnCount, 2);
    }

    void versionsOnNeighbouringRowsShareAColumn()
    {
        // "v" is one snapshot right above where merged "x" ends: both fit in column 1.
        const QList<Snapshot> snapshots{
            snap("c3", {"m1"}),
            snap("v1", {"m1"}),
            snap("m1", {"c1", "x1"}, "Merge branch 'x'"), snap("x1", {"c1"}),
            snap("c1", {}),
        };
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "c3"), tip("v", "v1")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes[laneOf(timeline, QStringLiteral("v"))].column, 1);
        QCOMPARE(timeline.lanes[laneOf(timeline, QStringLiteral("x"))].column, 1);
        QCOMPARE(timeline.columnCount, 2);
    }

    void overlappingVersionsGetTheirOwnColumns()
    {
        // Two versions both started from c1 and are still being worked on.
        const QList<Snapshot> snapshots{snap("a2", {"a1"}), snap("b2", {"b1"}), snap("a1", {"c1"}),
                                        snap("b1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "c1"), tip("a", "a2"), tip("b", "b2")},
                                                QStringLiteral("main"), {});
        QCOMPARE(timeline.columnCount, 3);
        QVERIFY(timeline.lanes[laneOf(timeline, QStringLiteral("a"))].column
                != timeline.lanes[laneOf(timeline, QStringLiteral("b"))].column);
        QCOMPARE(timeline.arrows.size(), 2);
    }

    void currentVersionIsLeftmostButMainKeepsSharedHistory()
    {
        const QList<Snapshot> snapshots{snap("c2", {"c1"}), snap("f1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("feature", "f1"), tip("main", "c2")},
                                                QStringLiteral("feature"), {});
        const int feature = laneOf(timeline, QStringLiteral("feature"));
        const int main = laneOf(timeline, QStringLiteral("main"));
        QCOMPARE(timeline.lanes[feature].column, 0);
        QCOMPARE(timeline.lanes[main].column, 1);
        QVERIFY(timeline.lanes[feature].isCurrent);
        QCOMPARE(timeline.rows[2].lane, main); // the shared first snapshot stays on main
        QVERIFY(timeline.arrows.contains(TimelineArrow{Kind::Started, 1, main, feature}));
    }

    void notUploadedMarks()
    {
        const Timeline timeline = buildTimeline({snap("c2", {"c1"}), snap("c1", {})}, {tip("main", "c2")},
                                                QStringLiteral("main"), {id("c2")});
        QVERIFY(timeline.rows[0].notUploaded);
        QVERIFY(!timeline.rows[1].notUploaded);
    }

    void firstParentOnlyHasNoArrows()
    {
        // "Only this version": the merged side's snapshots aren't in the list.
        const Timeline timeline = buildTimeline({snap("m", {"c1", "f1"}, "Merge branch 'x'"), snap("c1", {})},
                                                {tip("main", "m")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes.size(), 1);
        QVERIFY(timeline.arrows.isEmpty());
    }

    void emptyHistory()
    {
        const Timeline timeline = buildTimeline({}, {}, QString(), {});
        QVERIFY(timeline.isEmpty());
        QCOMPARE(timeline.columnCount, 0);
    }
};

QTEST_GUILESS_MAIN(TestTimelineLayout)
#include "tst_timelinelayout.moc"
