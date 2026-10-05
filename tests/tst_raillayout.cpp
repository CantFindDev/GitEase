#include "core/history/RailLayout.h"

#include <QElapsedTimer>
#include <QTest>

using namespace gitease::core;

// The Timeline rail's rows: the Changed files card first, author runs split by person and by a
// day's gap, kept work only while Put aside is open, incoming snapshots where they will be after
// Sync, and notes listed only under the chosen snapshot (docs/ui/04 §6).
class TestRailLayout : public QObject
{
    Q_OBJECT

private slots:
    void changedFilesCardIsAlwaysFirst();
    void runsSplitByAuthor();
    void runsSplitByADaysGap();
    void keptWorkShowsOnlyWhilePutAsideIsOpen();
    void incomingOnlySitsAboveSharedHistory();
    void unuploadedOnlyKeepsTheHistoryOrder();
    void incomingGoesBetweenMineAndShared();
    void incomingGoesBetweenMineAndSharedWithAMerge();
    void incomingJoinsAuthorRuns();
    void keptWorkStaysWithTheSnapshotItIsBasedOn();
    void notesFollowTheirSnapshotAndNoteSnapshotsAreHidden();
    void aLongHistoryIsQuick();

private:
    static TimelineRow snapshot(const QString &author, const QDateTime &when, const QString &id);
    static TimelineRow kept(const QDateTime &when);
    static TimelineRow mine(const QString &author, const QDateTime &when, const QString &id);
    static QStringList order(const RailInput &input);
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

TimelineRow TestRailLayout::mine(const QString &author, const QDateTime &when, const QString &id)
{
    TimelineRow row = snapshot(author, when, id);
    row.notUploaded = true;
    return row;
}

QStringList TestRailLayout::order(const RailInput &input)
{
    QStringList ids;
    for (const RailRow &row : buildRail(input)) {
        if (row.kind == RailRow::Kind::Snapshot)
            ids << input.history.rows.at(row.timelineRow).snapshot.id;
        else if (row.kind == RailRow::Kind::IncomingSnapshot)
            ids << QStringLiteral("in:") + input.incoming.at(row.incomingIndex).id;
        else if (row.kind == RailRow::Kind::PutAside)
            ids << QStringLiteral("kept");
    }
    return ids;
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

void TestRailLayout::keptWorkShowsOnlyWhilePutAsideIsOpen()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {snapshot(QStringLiteral("Mat"), now, QStringLiteral("a")), kept(now.addSecs(-60)),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-120), QStringLiteral("b"))};
    using K = RailRow::Kind;
    const QList<RailRow> history = buildRail(input);
    QCOMPARE(kinds(history), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::Snapshot}));

    input.showPutAside = true;
    const QList<RailRow> shown = buildRail(input);
    QCOMPARE(kinds(shown), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::PutAside, K::AuthorHeader, K::Snapshot}));
    QCOMPARE(shown.at(3).timelineRow, 1);
    QVERIFY(shown.at(2).lastInRun);
}

void TestRailLayout::incomingOnlySitsAboveSharedHistory()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.incoming = {snapshot(QStringLiteral("Ada"), now, QStringLiteral("x")).snapshot,
                      snapshot(QStringLiteral("Ada"), now.addSecs(-600), QStringLiteral("y")).snapshot};
    input.history.rows = {snapshot(QStringLiteral("Mat"), now.addDays(-1), QStringLiteral("a"))};
    QCOMPARE(order(input), (QStringList{QStringLiteral("in:x"), QStringLiteral("in:y"), QStringLiteral("a")}));
    const QList<RailRow> rows = buildRail(input);
    QCOMPARE(rows.at(2).incomingIndex, 0);
    QCOMPARE(rows.at(2).timelineRow, -1);
    QVERIFY(rows.at(2).selectable());
}

void TestRailLayout::unuploadedOnlyKeepsTheHistoryOrder()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {mine(QStringLiteral("Mat"), now, QStringLiteral("m2")),
                          mine(QStringLiteral("Mat"), now.addSecs(-60), QStringLiteral("m1")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-120), QStringLiteral("a"))};
    QCOMPARE(order(input), (QStringList{QStringLiteral("m2"), QStringLiteral("m1"), QStringLiteral("a")}));
}

void TestRailLayout::incomingGoesBetweenMineAndShared()
{
    // The owner's example: Ada's snapshots were made after "local3" and before "local4" was
    // uploaded; Sync replays "local4" on top of them, so it is drawn above them already.
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {mine(QStringLiteral("Mat"), now.addSecs(-3000), QStringLiteral("local4")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-6000), QStringLiteral("local3")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-7000), QStringLiteral("local2"))};
    input.incoming = {snapshot(QStringLiteral("Ada"), now, QStringLiteral("ada2")).snapshot,
                      snapshot(QStringLiteral("Ada"), now.addSecs(-5000), QStringLiteral("ada1")).snapshot};
    QCOMPARE(order(input), (QStringList{QStringLiteral("local4"), QStringLiteral("in:ada2"), QStringLiteral("in:ada1"),
                                        QStringLiteral("local3"), QStringLiteral("local2")}));
}

void TestRailLayout::incomingGoesBetweenMineAndSharedWithAMerge()
{
    // With a merge among the unpublished snapshots Sync merges instead of replaying; the merge
    // lists this version's own line first and what came in after it, the same order.
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    TimelineRow merge = mine(QStringLiteral("Mat"), now.addSecs(-100), QStringLiteral("merge"));
    merge.snapshot.parents = {QStringLiteral("m1"), QStringLiteral("side")};
    input.history.rows = {merge, mine(QStringLiteral("Mat"), now.addSecs(-200), QStringLiteral("m1")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-9000), QStringLiteral("a"))};
    input.incoming = {snapshot(QStringLiteral("Ada"), now, QStringLiteral("ada")).snapshot};
    QCOMPARE(order(input), (QStringList{QStringLiteral("merge"), QStringLiteral("m1"), QStringLiteral("in:ada"),
                                        QStringLiteral("a")}));
}

void TestRailLayout::incomingJoinsAuthorRuns()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.history.rows = {snapshot(QStringLiteral("Ada"), now.addSecs(-600), QStringLiteral("a"))};
    input.incoming = {snapshot(QStringLiteral("Ada"), now, QStringLiteral("x")).snapshot};
    using K = RailRow::Kind;
    const QList<RailRow> rows = buildRail(input);
    QCOMPARE(kinds(rows), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::IncomingSnapshot, K::Snapshot}));
    QCOMPARE(rows.at(1).runLength, 2);
    QVERIFY(rows.at(2).firstInRun);
    QVERIFY(rows.at(3).lastInRun);
}

void TestRailLayout::keptWorkStaysWithTheSnapshotItIsBasedOn()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    input.showPutAside = true;
    input.history.rows = {mine(QStringLiteral("Mat"), now, QStringLiteral("m1")), kept(now.addSecs(-60)),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-120), QStringLiteral("a"))};
    input.incoming = {snapshot(QStringLiteral("Ada"), now, QStringLiteral("x")).snapshot};
    QCOMPARE(order(input), (QStringList{QStringLiteral("m1"), QStringLiteral("in:x"), QStringLiteral("kept"),
                                        QStringLiteral("a")}));
}

void TestRailLayout::notesFollowTheirSnapshotAndNoteSnapshotsAreHidden()
{
    const QDateTime now(QDate(2026, 9, 29), QTime(12, 0));
    RailInput input;
    TimelineRow noteCarrier = snapshot(QStringLiteral("Mat"), now, QStringLiteral("n"));
    noteCarrier.snapshot.description = noteSnapshotMessage(QStringLiteral("Note on \"b\""));
    input.history.rows = {noteCarrier, snapshot(QStringLiteral("Mat"), now.addSecs(-60), QStringLiteral("b")),
                          snapshot(QStringLiteral("Mat"), now.addSecs(-120), QStringLiteral("c"))};
    input.history.headRow = 0;
    Note first;
    first.text = QStringLiteral("looks off");
    Note second = first;
    second.text = QStringLiteral("fixed in the next one");
    input.notes.insert(QStringLiteral("b"), {first, second});
    input.notesOpenFor = QStringLiteral("b");

    const QList<RailRow> rows = buildRail(input);
    using K = RailRow::Kind;
    QCOMPARE(kinds(rows), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::Note, K::Note, K::Snapshot}));
    QCOMPARE(rows.at(2).timelineRow, 1);
    QVERIFY(rows.at(2).here);
    QVERIFY(!rows.at(5).here);
    QCOMPARE(rows.at(1).runLength, 2);
    QCOMPARE(rows.at(3).noteSnapshot, QStringLiteral("b"));
    QCOMPARE(rows.at(4).noteIndex, 1);
    QCOMPARE(rows.at(4).timelineRow, 1);
    QVERIFY(rows.at(3).laneThrough);
    QVERIFY(rows.at(5).lastInRun);
    QCOMPARE(rows.at(2).noteCount, 2);
    QVERIFY(rows.at(2).notesOpen);

    input.notesOpenFor.clear();
    const QList<RailRow> folded = buildRail(input);
    QCOMPARE(kinds(folded), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::Snapshot}));
    QCOMPARE(folded.at(2).noteCount, 2);
    QVERIFY(!folded.at(2).notesOpen);

    input.notesOpenFor = QStringLiteral("c");
    input.notes.insert(QStringLiteral("c"), {first, second});
    const QList<RailRow> last = buildRail(input);
    QCOMPARE(kinds(last), (QList<K>{K::ChangedFiles, K::AuthorHeader, K::Snapshot, K::Snapshot, K::Note, K::Note}));
    QVERIFY(last.at(3).lastInRun);
    QVERIFY(last.at(4).laneThrough);
    QVERIFY(!last.at(5).laneThrough);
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
