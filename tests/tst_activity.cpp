#include "core/history/Activity.h"

#include <QTest>

using namespace gitease::core;

namespace {

const QDate kToday(2026, 10, 13);

/// A snapshot by `name` saved `daysAgo` days before kToday, at noon.
Snapshot saved(const QString &name, int daysAgo)
{
    Snapshot snapshot;
    snapshot.id = QStringLiteral("%1-%2").arg(name).arg(daysAgo);
    snapshot.authorName = name;
    snapshot.authorEmail = name.toLower() + QStringLiteral("@example.com");
    snapshot.when = QDateTime(kToday.addDays(-daysAgo), QTime(12, 0));
    snapshot.subject = QStringLiteral("Work");
    return snapshot;
}

const PersonActivity *find(const ActivitySummary &summary, const QString &name)
{
    for (const PersonActivity &person : summary.people) {
        if (person.name == name)
            return &person;
    }
    return nullptr;
}

} // namespace

// Who saved how much and how steadily: the numbers behind the Activity section.
class TestActivity : public QObject {
    Q_OBJECT

private slots:
    void evennessOfTheSameEveryBarIsOne();
    void evennessOfOneBurstIsLow();
    void twoADayIsSteadyAndABurstIsNot();
    void peopleAreOrderedTheWayAsked();
    void aNewcomerIsMeasuredFromTheirFirstSnapshot();
    void tooFewSnapshotsSayNothing();
    void aFewEveryWeekIsSteadyToo();
    void rangeLeavesOutOlderSnapshots();
    void longRangesUseWeeks();
    void samePersonWhateverTheLetterCase();
    void coloursFollowThePersonNotTheOrder();
    void nothingSavedIsEmpty();
};

void TestActivity::evennessOfTheSameEveryBarIsOne()
{
    QCOMPARE(evenness({2, 2, 2, 2}), 1.0);
    QCOMPARE(evenness({}), 0.0);
    QCOMPARE(evenness({0, 0, 0}), 0.0);
}

void TestActivity::evennessOfOneBurstIsLow()
{
    // The owner's example: 15 snapshots at once, then one three days later.
    const double burst = evenness({15, 0, 0, 1});
    QVERIFY2(burst > 0.25 && burst < 0.32, qPrintable(QString::number(burst)));
    QCOMPARE(evenness({0, 0, 0, 8}), 0.25); // everything in one bar of four
}

void TestActivity::twoADayIsSteadyAndABurstIsNot()
{
    QList<Snapshot> snapshots;
    for (int day = 0; day < 8; ++day)
        snapshots << saved(QStringLiteral("Ada"), day) << saved(QStringLiteral("Ada"), day);
    for (int i = 0; i < 15; ++i)
        snapshots << saved(QStringLiteral("Bo"), 7);
    snapshots << saved(QStringLiteral("Bo"), 4);

    const ActivitySummary summary = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Steadiest, kToday);
    QCOMPARE(summary.total, 32);
    QCOMPARE(summary.barDays, 1);
    QCOMPARE(summary.barStarts.size(), 30);
    QCOMPARE(summary.barStarts.last(), kToday);
    const PersonActivity *ada = find(summary, QStringLiteral("Ada"));
    const PersonActivity *bo = find(summary, QStringLiteral("Bo"));
    QVERIFY(ada && bo);
    QCOMPARE(ada->count, 16);
    QCOMPARE(ada->activeDays, 8);
    QCOMPARE(ada->steadiness, 1.0);
    QCOMPARE(ada->kind(), Steadiness::Steady);
    QCOMPARE(bo->count, 16);
    QCOMPARE(bo->activeDays, 2);
    QCOMPARE(bo->kind(), Steadiness::Bursts);
    QCOMPARE(summary.people.first().name, QStringLiteral("Ada"));
    QCOMPARE(ada->perBar.last(), 2);
    QCOMPARE(bo->perBar.at(29 - 7), 15);
}

void TestActivity::peopleAreOrderedTheWayAsked()
{
    QList<Snapshot> snapshots;
    for (int day = 0; day < 10; ++day)
        snapshots << saved(QStringLiteral("Ada"), day); // 10, steady
    for (int i = 0; i < 12; ++i)
        snapshots << saved(QStringLiteral("Bo"), 9); // 12, one burst
    snapshots << saved(QStringLiteral("Cy"), 9) << saved(QStringLiteral("Cy"), 5) << saved(QStringLiteral("Cy"), 0); // 3, spread thin

    const auto first = [&](ActivityOrder order) {
        return summariseActivity(snapshots, ActivityRange::Month, order, kToday).people.first().name;
    };
    QCOMPARE(first(ActivityOrder::Count), QStringLiteral("Bo"));
    QCOMPARE(first(ActivityOrder::Steadiest), QStringLiteral("Ada"));
    // Overall: Ada's ten steady snapshots outweigh Bo's twelve in one go.
    QCOMPARE(first(ActivityOrder::Overall), QStringLiteral("Ada"));
    const ActivitySummary overall = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Overall, kToday);
    QCOMPARE(overall.people.at(1).name, QStringLiteral("Bo"));
    QCOMPARE(overall.people.at(2).name, QStringLiteral("Cy"));
}

void TestActivity::aNewcomerIsMeasuredFromTheirFirstSnapshot()
{
    // Six days in the project, a snapshot on each: steady, though the range is thirty days.
    QList<Snapshot> snapshots;
    for (int day = 0; day < 6; ++day)
        snapshots << saved(QStringLiteral("Ada"), day);
    const ActivitySummary summary = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Overall, kToday);
    QCOMPARE(summary.people.first().steadiness, 1.0);

    // Someone here since long before the range is measured over all of it.
    snapshots << saved(QStringLiteral("Ada"), 200);
    const ActivitySummary old = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Overall, kToday);
    QCOMPARE(old.people.first().count, 6);
    QVERIFY(old.people.first().steadiness < 0.25);
}

void TestActivity::tooFewSnapshotsSayNothing()
{
    const QList<Snapshot> snapshots{saved(QStringLiteral("Ada"), 9), saved(QStringLiteral("Ada"), 0)};
    const ActivitySummary summary = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Steadiest, kToday);
    QCOMPARE(summary.people.first().steadiness, -1.0);
    QCOMPARE(summary.people.first().kind(), Steadiness::Unknown);
}

void TestActivity::aFewEveryWeekIsSteadyToo()
{
    // One or two snapshots a week for three weeks: never two days running, but a rhythm all the same.
    QList<Snapshot> snapshots;
    for (const int day : {18, 17, 11, 4, 3})
        snapshots << saved(QStringLiteral("Lin"), day);
    const ActivitySummary summary = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Overall, kToday);
    QCOMPARE(summary.people.first().kind(), Steadiness::Steady);

    // Sixteen in one day and nothing for three weeks is a burst by the day and by the week.
    QList<Snapshot> burst;
    for (int i = 0; i < 16; ++i)
        burst << saved(QStringLiteral("Bo"), 20);
    QCOMPARE(summariseActivity(burst, ActivityRange::Month, ActivityOrder::Overall, kToday).people.first().kind(), Steadiness::Bursts);
}

void TestActivity::rangeLeavesOutOlderSnapshots()
{
    const QList<Snapshot> snapshots{saved(QStringLiteral("Ada"), 0), saved(QStringLiteral("Ada"), 29), saved(QStringLiteral("Ada"), 30),
                                    saved(QStringLiteral("Bo"), 100)};
    const ActivitySummary month = summariseActivity(snapshots, ActivityRange::Month, ActivityOrder::Count, kToday);
    QCOMPARE(month.total, 2);
    QCOMPARE(month.people.size(), 1); // Bo saved nothing in this time
    QCOMPARE(month.people.first().snapshots.size(), 2);
    QCOMPARE(month.people.first().snapshots.first().id, QStringLiteral("Ada-0")); // newest first

    const ActivitySummary everything = summariseActivity(snapshots, ActivityRange::Everything, ActivityOrder::Count, kToday);
    QCOMPARE(everything.total, 4);
    QCOMPARE(everything.people.size(), 2);
    QVERIFY(everything.barStarts.first() <= kToday.addDays(-100));
}

void TestActivity::longRangesUseWeeks()
{
    const QList<Snapshot> snapshots{saved(QStringLiteral("Ada"), 0), saved(QStringLiteral("Ada"), 6), saved(QStringLiteral("Ada"), 7)};
    const ActivitySummary summary = summariseActivity(snapshots, ActivityRange::Quarter, ActivityOrder::Count, kToday);
    QCOMPARE(summary.barDays, 7);
    QCOMPARE(summary.barStarts.size(), 13);
    QCOMPARE(summary.barStarts.last(), kToday.addDays(-6)); // the newest week ends today
    QCOMPARE(summary.people.first().perBar.last(), 2);
    QCOMPARE(summary.people.first().perBar.at(11), 1);
    QCOMPARE(summariseActivity(snapshots, ActivityRange::Year, ActivityOrder::Count, kToday).barDays, 7);
}

void TestActivity::samePersonWhateverTheLetterCase()
{
    Snapshot shouted = saved(QStringLiteral("Ada"), 1);
    shouted.authorEmail = QStringLiteral(" ADA@Example.com ");
    shouted.authorName = QStringLiteral("Ada L.");
    const ActivitySummary summary = summariseActivity({saved(QStringLiteral("Ada"), 3), shouted}, ActivityRange::Month, ActivityOrder::Count, kToday);
    QCOMPARE(summary.people.size(), 1);
    QCOMPARE(summary.people.first().count, 2);
    QCOMPARE(summary.people.first().name, QStringLiteral("Ada L.")); // the name on the newest snapshot
    QCOMPARE(summary.people.first().email, QStringLiteral("ada@example.com"));
}

void TestActivity::coloursFollowThePersonNotTheOrder()
{
    // Bo has saved the most over the project's life, Ada the most this month.
    QList<Snapshot> snapshots;
    for (int i = 0; i < 20; ++i)
        snapshots << saved(QStringLiteral("Bo"), 200 + i);
    snapshots << saved(QStringLiteral("Bo"), 2);
    for (int day = 0; day < 5; ++day)
        snapshots << saved(QStringLiteral("Ada"), day);
    for (const ActivityOrder order : {ActivityOrder::Overall, ActivityOrder::Count, ActivityOrder::Steadiest}) {
        for (const ActivityRange range : {ActivityRange::Month, ActivityRange::Everything}) {
            const ActivitySummary summary = summariseActivity(snapshots, range, order, kToday);
            QCOMPARE(find(summary, QStringLiteral("Bo"))->series, 0);
            QCOMPARE(find(summary, QStringLiteral("Ada"))->series, 1);
        }
    }
}

void TestActivity::nothingSavedIsEmpty()
{
    const ActivitySummary summary = summariseActivity({}, ActivityRange::Everything, ActivityOrder::Overall, kToday);
    QVERIFY(summary.isEmpty());
    QVERIFY(summary.people.isEmpty());
    QCOMPARE(summary.barStarts.size(), 1);
}

QTEST_APPLESS_MAIN(TestActivity)
#include "tst_activity.moc"
