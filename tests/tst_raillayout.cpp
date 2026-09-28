#include "core/history/RailLayout.h"

#include <QElapsedTimer>
#include <QTest>

using namespace gitease::core;

// The Timeline rail's rows: the Changed files card first, author runs split by person and by a
// day's gap, kept work where the timeline has it, and the put-aside switch (docs/ui/04 §6).
class TestRailLayout : public QObject
{
    Q_OBJECT

private slots:
    void changedFilesCardIsAlwaysFirst();
    void runsSplitByAuthor();
    void runsSplitByADaysGap();
    void keptWorkInterruptsARunAndCanBeHidden();
    void aLongHistoryIsQuick();

private:
    static TimelineRow snapshot(const QString &author, const QDateTime &when, const QString &id);
    static TimelineRow kept(const QDateTime &when);
    static QList<RailRow::Kind> kinds(const QList<RailRow> &rows);
};

TimelineRow TestRailLayout::snapshot(const QString &author, const QDateTime &when, const QString &id)
{
    TimelineRow row;
    row.snapshot.id = id;
    row.snapshot.authorName = author;
    row.snapshot.authorEmail = author.toLower() + QStringLiteral("@example.com");
    row.snapshot.when = when;
    return row;
}

TimelineRow TestRailLayout::kept(const QDateTime &when)
{
    TimelineRow row;
    row.isKept = true;
    row.kept.when = when;
    row.kept.ref = QStringLiteral("refs/gitease/aside/1");
    return row;
}

QList<RailRow::Kind> TestRailLayout::kinds(const QList<RailRow> &rows)
{
    QList<RailRow::Kind> result;
    for (const RailRow &row : rows)
        result.append(row.kind);
    return result;
}

void TestRailLayout::changedFilesCardIsAlwaysFirst()
{
    const QList<RailRow> empty = buildRail({});
    QCOMPARE(empty.size(), 1);
    QCOMPARE(empty.first().kind, RailRow::Kind::ChangedFiles);
    QVERIFY(empty.first().selectable());
}

void TestRailLayout::runsSplitByAuthor()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {snapshot(QStringLiteral("Mat"), now, QStringLiteral("a")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-3600), QStringLiteral("b")),
                          snapshot(QStringLiteral("Ada"), now.addSecs(-7200), QStringLiteral("c"))};
    const QList<RailRow> rows = buildRail(input);
    using K = RailRow::Kind;
    QCOMPARE(kinds(rows), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::Snapshot, K::AuthorHeader, K::Snapshot}));
    QCOMPARE(rows.at(1).author, QStringLiteral("Mat"));
    QCOMPARE(rows.at(1).runLength, 2);
    QCOMPARE(rows.at(1).when, now);
    QVERIFY(!rows.at(1).selectable());
    QVERIFY(rows.at(2).firstInRun && !rows.at(2).lastInRun);
    QVERIFY(!rows.at(3).firstInRun && rows.at(3).lastInRun);
    QCOMPARE(rows.at(4).author, QStringLiteral("Ada"));
    QVERIFY(rows.at(5).firstInRun && rows.at(5).lastInRun);
    QCOMPARE(rows.at(5).timelineRow, 2);
}

void TestRailLayout::runsSplitByADaysGap()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {snapshot(QStringLiteral("Mat"), now, QStringLiteral("a")),
                          snapshot(QStringLiteral("Mat"), now.addDays(-3), QStringLiteral("b"))};
    const QList<RailRow> rows = buildRail(input);
    using K = RailRow::Kind;
    QCOMPARE(kinds(rows), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::AuthorHeader, K::Snapshot}));
    QCOMPARE(rows.at(3).when, now.addDays(-3));
}

void TestRailLayout::keptWorkInterruptsARunAndCanBeHidden()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {snapshot(QStringLiteral("Mat"), now, QStringLiteral("a")), kept(now.addSecs(-60)),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-120), QStringLiteral("b"))};
    using K = RailRow::Kind;
    const QList<RailRow> shown = buildRail(input);
    QCOMPARE(kinds(shown), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::PutAside, K::AuthorHeader, K::Snapshot}));
    QCOMPARE(shown.at(3).timelineRow, 1);
    QVERIFY(shown.at(2).lastInRun);

    input.showPutAside = false;
    const QList<RailRow> hidden = buildRail(input);
    // Hidden kept work still ends the run, so the header after it is not a surprise when it is shown.
    QCOMPARE(kinds(hidden), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::AuthorHeader, K::Snapshot}));
}

void TestRailLayout::aLongHistoryIsQuick()
{
    // 50,000 snapshots, the size the graph is benchmarked at, by a handful of people.
    RailInput input;
    const QDateTime start(QDate(2026, 1, 1), QTime(9, 0));
    const QStringList people{QStringLiteral("Mat"), QStringLiteral("Ada"), QStringLiteral("Işık")};
    for (int i = 0; i < 50000; ++i)
        input.history.rows.append(snapshot(people.at((i / 7) % people.size()), start.addSecs(-i * 600), QString::number(i)));
    QElapsedTimer timer;
    timer.start();
    const QList<RailRow> rows = buildRail(input);
    QVERIFY(rows.size() > 50000);
    // A debug build checks every container access, so it gets three times the room, as the graph's
    // benchmark does; the release budget is what the rail has to meet.
#ifdef QT_DEBUG
    constexpr qint64 budget = 6000;
#else
    constexpr qint64 budget = 2000;
#endif
    QVERIFY2(timer.elapsed() < budget, qPrintable(QString::number(timer.elapsed())));
}

QTEST_MAIN(TestRailLayout)
#include "tst_raillayout.moc"
