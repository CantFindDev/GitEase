#include "core/history/TimelineLayout.h"
#include "core/history/VersionCards.h"

#include <QTest>

#include <algorithm>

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
    void onlineAheadContinuesTheVersionsLane()
    {
        // origin/main has o2, o1 on top of main's c2: they join main's lane, marked not got yet.
        const QList<Snapshot> snapshots{snap("o2", {"o1"}), snap("o1", {"c2"}), snap("c2", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "c2")}, QStringLiteral("main"), {}, {}, id("c2"),
                                                {tip("main", "o2")}, {id("o2"), id("o1")});
        QCOMPARE(timeline.lanes.size(), 1);
        QVERIFY(timeline.arrows.isEmpty());
        for (const TimelineRow &row : timeline.rows)
            QCOMPARE(row.lane, 0);
        QVERIFY(timeline.rows[0].notGotYet);
        QVERIFY(timeline.rows[1].notGotYet);
        QVERIFY(!timeline.rows[2].notGotYet);
        QCOMPARE(timeline.headRow, 2);
    }

    void onlineThatWentAnotherWayGetsItsOwnLaneInTheSameColour()
    {
        // main has m1 on c1, origin/main has o1 on c1: two lanes, both main's colour, one current.
        const QList<Snapshot> snapshots{snap("o1", {"c1"}), snap("m1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m1")}, QStringLiteral("main"), {}, {}, id("m1"),
                                                {tip("main", "o1")}, {id("o1")});
        QCOMPARE(timeline.lanes.size(), 2);
        QCOMPARE(timeline.lanes[0].colorIndex, timeline.lanes[1].colorIndex);
        QCOMPARE(int(std::count_if(timeline.lanes.cbegin(), timeline.lanes.cend(),
                                   [](const TimelineLane &lane) { return lane.isCurrent; })), 1);
        QVERIFY(timeline.rows[0].notGotYet);
        QVERIFY(timeline.lanes[timeline.rows[0].lane].online);
        QCOMPARE(timeline.arrows.size(), 1);
        QCOMPARE(timeline.arrows[0].kind, TimelineArrow::Kind::Started);
    }

    void versionsOnTheSameSnapshotAreMarkedNotLost()
    {
        const QList<Snapshot> snapshots{snap("m", {"a", "d"}, QStringLiteral("Brought in dev")), snap("d", {"c1"}),
                                        snap("a", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m"), tip("art", "m"), tip("dev", "m")},
                                                QStringLiteral("dev"), {}, {}, id("m"));
        QCOMPARE(timeline.marks.size(), 2);
        QStringList names;
        for (const TimelineMark &mark : timeline.marks) {
            names.append(mark.name);
            QVERIFY(mark.row >= 0 && mark.row < timeline.rows.size());
            QCOMPARE(timeline.lanes[timeline.rows[mark.row].lane].name, QStringLiteral("main"));
        }
        names.sort();
        QCOMPARE(names, QStringList({QStringLiteral("art"), QStringLiteral("dev")}));
        const auto dev = std::find_if(timeline.marks.cbegin(), timeline.marks.cend(),
                                      [](const TimelineMark &mark) { return mark.name == QLatin1StringView("dev"); });
        QVERIFY(dev->isCurrent);
    }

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

    void versionStartedAndBroughtBackWithoutMergeRows()
    {
        // Newest first: m merges cover-ideas (f1, f2) into main (c1, c2). The merge itself isn't shown.
        const QList<Snapshot> snapshots{snap("m", {"c2", "f2"}, "Merge branch 'cover-ideas'"), snap("f2", {"f1"}),
                                        snap("c2", {"c1"}), snap("f1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("cover-ideas", "f2"), tip("main", "m")},
                                                QStringLiteral("main"), {}, {}, id("m"));
        const int main = laneOf(timeline, QStringLiteral("main"));
        const int cover = laneOf(timeline, QStringLiteral("cover-ideas"));
        QVERIFY(main >= 0 && cover >= 0);
        QCOMPARE(timeline.lanes[main].column, 0); // current version always on the left
        QCOMPARE(timeline.lanes[cover].column, 1);
        QVERIFY(timeline.lanes[cover].fromVersion);

        QCOMPARE(timeline.rows.size(), 4);
        QCOMPARE(timeline.rows[0].snapshot.id, id("f2"));
        QCOMPARE(timeline.rows[0].lane, cover);
        QCOMPARE(timeline.rows[1].lane, main);
        QCOMPARE(timeline.rows[2].lane, cover);
        QCOMPARE(timeline.rows[3].lane, main);

        QCOMPARE(timeline.arrows.size(), 2);
        QVERIFY(timeline.arrows.contains(TimelineArrow{Kind::Started, 2, main, cover}));
        // Drawn from the snapshot that came in, since the merge row is hidden.
        QVERIFY(timeline.arrows.contains(TimelineArrow{Kind::BroughtIn, 0, cover, main}));
        QCOMPARE(timeline.lanes[cover].topRow, 0);
        QCOMPARE(timeline.lanes[cover].bottomRow, 2);
        // main's latest snapshot and "you are here" move to the newest visible main snapshot.
        QCOMPARE(timeline.lanes[main].tipRow, 1);
        QCOMPARE(timeline.headRow, 1);
    }

    void deletedVersionIsNamedFromItsMerge()
    {
        const QList<Snapshot> snapshots{snap("m", {"c2", "f1"}, "Merge branch 'cover-ideas' into main"),
                                        snap("f1", {"c1"}), snap("c2", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        const int cover = laneOf(timeline, QStringLiteral("cover-ideas"));
        QVERIFY(cover >= 0);
        QVERIFY(!timeline.lanes[cover].fromVersion);
        QCOMPARE(timeline.rows[0].lane, cover);
    }

    void gitEaseBringInIsNamedToo()
    {
        const QList<Snapshot> snapshots{snap("m", {"c2", "f1"}, "Brought in villain-sketches"), snap("f1", {"c1"}),
                                        snap("c2", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        QVERIFY(laneOf(timeline, QStringLiteral("villain-sketches")) >= 0);
    }

    void unnamedLeftoversGetAGenericName()
    {
        const QList<Snapshot> snapshots{snap("m", {"c1", "x1"}, "Combine work"), snap("x1", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes.size(), 2);
        QCOMPARE(timeline.lanes[timeline.rows[0].lane].name, QStringLiteral("Earlier version"));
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

    void keptWorkAppearsAboveItsSnapshot()
    {
        QDateTime t0 = QDateTime::fromSecsSinceEpoch(1758000000);
        Snapshot c3 = snap("c3", {"c2"});
        Snapshot c2 = snap("c2", {"c1"});
        Snapshot c1 = snap("c1", {});
        c3.when = t0.addSecs(300);
        c2.when = t0.addSecs(200);
        c1.when = t0.addSecs(100);

        PutAsideEntry recent; // put aside after c3 was saved, based on c3
        recent.id = id("k1");
        recent.baseId = id("c3");
        recent.when = t0.addSecs(400);
        PutAsideEntry older; // put aside long ago while on c1
        older.id = id("k2");
        older.baseId = id("c1");
        older.when = t0.addSecs(150);
        PutAsideEntry noBase; // from before the first snapshot: can't be shown on a lane
        noBase.id = id("k3");

        const Timeline timeline = buildTimeline({c3, c2, c1}, {tip("main", "c3")}, QStringLiteral("main"), {},
                                                {recent, older, noBase}, id("c3"));
        QCOMPARE(timeline.rows.size(), 5);
        QVERIFY(timeline.rows[0].isKept);
        QCOMPARE(timeline.rows[0].kept.id, id("k1"));
        QCOMPARE(timeline.rows[1].snapshot.id, id("c3"));
        QCOMPARE(timeline.rows[2].snapshot.id, id("c2"));
        QVERIFY(timeline.rows[3].isKept); // by time, between c2 and c1
        QCOMPARE(timeline.rows[3].kept.id, id("k2"));
        QCOMPARE(timeline.rows[4].snapshot.id, id("c1"));
        QCOMPARE(timeline.rows[0].lane, timeline.rows[1].lane);
        QCOMPARE(timeline.headRow, 1);
        QCOMPARE(timeline.lanes[0].topRow, 0);
        QCOMPARE(timeline.lanes[0].tipRow, 1);
    }

    void keptWorkIsNeverBelowItsBase()
    {
        // Clock differences can make kept work look older than its snapshot; it still goes above it.
        Snapshot c2 = snap("c2", {"c1"});
        Snapshot c1 = snap("c1", {});
        c2.when = QDateTime::fromSecsSinceEpoch(2000);
        c1.when = QDateTime::fromSecsSinceEpoch(1000);
        PutAsideEntry kept;
        kept.id = id("k1");
        kept.baseId = id("c2");
        kept.when = QDateTime::fromSecsSinceEpoch(500);
        const Timeline timeline = buildTimeline({c2, c1}, {tip("main", "c2")}, QStringLiteral("main"), {}, {kept});
        QVERIFY(timeline.rows[0].isKept);
        QCOMPARE(timeline.rows[1].snapshot.id, id("c2"));
    }

    void visitingAnOldSnapshotMarksIt()
    {
        const Timeline timeline = buildTimeline({snap("c3", {"c2"}), snap("c2", {"c1"}), snap("c1", {})},
                                                {tip("main", "c3")}, QString(), {}, {}, id("c2"));
        QCOMPARE(timeline.headRow, 1);
        QVERIFY(!timeline.lanes[0].isCurrent); // no current version while visiting
    }

    void versionColorsAreStable()
    {
        const QHash<QString, int> colors = versionColors({QStringLiteral("main"), QStringLiteral("cover-ideas"),
                                                          QStringLiteral("ending"), QStringLiteral("sketches")});
        QCOMPARE(colors.value(QStringLiteral("main")), 0);
        QList<int> others{colors.value(QStringLiteral("cover-ideas")), colors.value(QStringLiteral("ending")),
                          colors.value(QStringLiteral("sketches"))};
        for (int color : others) {
            QVERIFY(color > 0);
            QVERIFY(color < kTimelineGoneColor);
        }
        std::sort(others.begin(), others.end());
        QVERIFY(std::adjacent_find(others.begin(), others.end()) == others.end()); // all different
        // Same answer in any order, and whichever version is current.
        QCOMPARE(versionColors({QStringLiteral("sketches"), QStringLiteral("ending"), QStringLiteral("main"),
                                QStringLiteral("cover-ideas")}),
                 colors);
        const QList<Snapshot> snapshots{snap("f1", {"c1"}), snap("c1", {})};
        const QList<VersionTip> tips{tip("main", "c1"), tip("cover-ideas", "f1")};
        const Timeline onMain = buildTimeline(snapshots, tips, QStringLiteral("main"), {});
        const Timeline onCover = buildTimeline(snapshots, tips, QStringLiteral("cover-ideas"), {});
        QCOMPARE(onMain.lanes[laneOf(onMain, QStringLiteral("cover-ideas"))].colorIndex, colors.value(QStringLiteral("cover-ideas")));
        QCOMPARE(onCover.lanes[laneOf(onCover, QStringLiteral("cover-ideas"))].colorIndex, colors.value(QStringLiteral("cover-ideas")));
        QCOMPARE(onCover.lanes[laneOf(onCover, QStringLiteral("main"))].colorIndex, 0);
    }

    void deletedVersionsAreGray()
    {
        const QList<Snapshot> snapshots{snap("m", {"c2", "f1"}, "Merge branch 'cover-ideas' into main"),
                                        snap("f1", {"c1"}), snap("c2", {"c1"}), snap("c1", {})};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m")}, QStringLiteral("main"), {});
        QCOMPARE(timeline.lanes[laneOf(timeline, QStringLiteral("cover-ideas"))].colorIndex, kTimelineGoneColor);
    }

    void versionHistoryIsOneLineWithOrigins()
    {
        // feature started from main's c1, brought in main's c2 later (m), then saved f2.
        const QList<Snapshot> snapshots{snap("f2", {"m"}), snap("m", {"f1", "c2"}, "Brought in main"), snap("c3", {"c2"}),
                                        snap("c2", {"c1"}), snap("f1", {"c1"}), snap("c1", {})};
        const QList<VersionTip> tips{tip("main", "c3"), tip("feature", "f2")};
        const QSet<QString> inHistory{id("f2"), id("m"), id("c2"), id("f1"), id("c1")};
        PutAsideEntry kept;
        kept.id = id("k1");
        kept.baseId = id("f2");
        PutAsideEntry elsewhere; // based on a snapshot that isn't part of this version
        elsewhere.id = id("k2");
        elsewhere.baseId = id("c3");

        const Timeline history = buildVersionHistory(snapshots, tips, QStringLiteral("feature"), {}, {kept, elsewhere},
                                                     id("f2"), inHistory);
        QCOMPARE(history.lanes.size(), 1);
        QCOMPARE(history.columnCount, 1);
        QVERIFY(history.arrows.isEmpty());
        QCOMPARE(history.lanes[0].name, QStringLiteral("feature"));
        QCOMPARE(history.lanes[0].colorIndex, versionColors({QStringLiteral("main"), QStringLiteral("feature")}).value(QStringLiteral("feature")));

        QStringList ids;
        for (const TimelineRow &row : history.rows) {
            QCOMPARE(row.lane, 0);
            ids.append(row.isKept ? QStringLiteral("kept:") + row.kept.id : row.snapshot.id);
        }
        QCOMPARE(ids, (QStringList{QStringLiteral("kept:") + id("k1"), id("f2"), id("c2"), id("f1"), id("c1")}));
        QCOMPARE(history.headRow, 1);
        QCOMPARE(history.lanes[0].tipRow, 1);
        QVERIFY(history.rows[1].cameFrom.isEmpty());
        QCOMPARE(history.rows[2].cameFrom, QStringLiteral("main"));
        QCOMPARE(history.rows[2].cameFromColor, 0);
        QVERIFY(history.rows[3].cameFrom.isEmpty());
        QCOMPARE(history.rows[4].cameFrom, QStringLiteral("main"));
    }

    void versionHistoryWhileVisiting()
    {
        const QList<Snapshot> snapshots{snap("c3", {"c2"}), snap("c2", {"c1"}), snap("c1", {})};
        const Timeline history = buildVersionHistory(snapshots, {tip("main", "c3")}, QString(), {}, {}, id("c2"),
                                                     {id("c2"), id("c1")});
        QCOMPARE(history.rows.size(), 2);
        QCOMPARE(history.headRow, 0);
        QVERIFY(!history.lanes[0].isCurrent);
        QCOMPARE(history.lanes[0].tipRow, -1);
        QCOMPARE(history.lanes[0].name, QStringLiteral("main"));
        QVERIFY(history.rows[1].cameFrom.isEmpty());
    }

    void versionCards()
    {
        // main: c1 -> c2 -> m (brings in the deleted cover-ideas: f1, f2); sad-ending: s1 on top of c2.
        const QList<Snapshot> snapshots{snap("s1", {"c2"}, "Sad ending"), snap("m", {"c2", "f2"}, "Brought in cover-ideas"),
                                        snap("f2", {"f1"}, "Lighthouse"), snap("c2", {"c1"}, "Chapter 2"),
                                        snap("f1", {"c1"}, "Orange cover"), snap("c1", {}, "First")};
        const Timeline timeline = buildTimeline(snapshots, {tip("main", "m"), tip("sad-ending", "s1")},
                                                QStringLiteral("main"), {}, {}, id("m"));
        VersionInfo main;
        main.name = QStringLiteral("main");
        main.isCurrent = true;
        VersionInfo sad;
        sad.name = QStringLiteral("sad-ending");
        sad.notInCurrent = 1;
        VersionInfo empty; // a version without snapshots of its own
        empty.name = QStringLiteral("empty-idea");
        empty.isMergedIntoCurrent = true;

        const QList<VersionCard> cards = buildVersionCards(timeline, {main, sad, empty});
        QCOMPARE(cards.size(), 4);
        QCOMPARE(cards[0].name, QStringLiteral("main"));
        QVERIFY(cards[0].isCurrent);
        QCOMPARE(cards[0].colorIndex, 0);
        QCOMPARE(cards[1].name, QStringLiteral("sad-ending"));
        QCOMPARE(cards[1].notInCurrent, 1);
        QCOMPARE(cards[1].startedFrom, QStringLiteral("main"));
        QCOMPARE(cards[1].startedAtSubject, QStringLiteral("Chapter 2"));
        QCOMPARE(cards[2].name, QStringLiteral("empty-idea"));
        QVERIFY(cards[2].rows.isEmpty());

        const VersionCard &cover = cards[3];
        QCOMPARE(cover.name, QStringLiteral("cover-ideas"));
        QVERIFY(!cover.exists);
        QCOMPARE(cover.colorIndex, kTimelineGoneColor);
        QCOMPARE(cover.rows.size(), 2);
        QCOMPARE(timeline.rows[cover.rows[0]].snapshot.subject, QStringLiteral("Lighthouse")); // newest first
        QCOMPARE(cover.startedFrom, QStringLiteral("main"));
        QCOMPARE(cover.startedAtSubject, QStringLiteral("First"));
        QCOMPARE(cover.broughtInto, QStringList{QStringLiteral("main")});

        for (const VersionCard &card : cards) {
            for (int row : card.rows)
                QCOMPARE(timeline.lanes[timeline.rows[row].lane].name, card.name);
        }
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
