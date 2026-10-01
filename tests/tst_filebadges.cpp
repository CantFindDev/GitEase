#include "core/model/FileBadges.h"

#include <QTest>

using namespace gitease::core;

// The badges after a file's name: one fixed order in every list, and the faded look only for
// files someone else reserved (docs/ui/fixes/03 FL-3, FL-4).
class TestFileBadges : public QObject
{
    Q_OBJECT

private slots:
    void noFactsNoBadges()
    {
        QVERIFY(badgesFor({}).isEmpty());
        QVERIFY(!looksDecayed({}));
    }

    void orderIsNotesThenReservedThenStored()
    {
        FileFacts facts;
        facts.storedSeparately = true;
        facts.lockOwner = QStringLiteral("Ada");
        facts.noteCount = 2;
        const QList<FileBadge> badges = badgesFor(facts);
        QCOMPARE(badges.size(), 3);
        QCOMPARE(badges.at(0).kind, FileBadge::Kind::Notes);
        QCOMPARE(badges.at(0).count, 2);
        QCOMPARE(badges.at(1).kind, FileBadge::Kind::Reserved);
        QCOMPARE(badges.at(1).person, QStringLiteral("Ada"));
        QCOMPARE(badges.at(2).kind, FileBadge::Kind::StoredSeparately);
    }

    void anySubsetKeepsTheOrder()
    {
        FileFacts facts;
        facts.storedSeparately = true;
        facts.noteCount = 1;
        const QList<FileBadge> badges = badgesFor(facts);
        QCOMPARE(badges.size(), 2);
        QCOMPARE(badges.at(0).kind, FileBadge::Kind::Notes);
        QCOMPARE(badges.at(1).kind, FileBadge::Kind::StoredSeparately);
    }

    void onlySomeoneElsesReservationDecays()
    {
        FileFacts mine;
        mine.lockOwner = QStringLiteral("Me");
        mine.lockIsMine = true;
        QVERIFY(!looksDecayed(mine));
        QVERIFY(badgesFor(mine).at(0).mine);
        FileFacts theirs;
        theirs.lockOwner = QStringLiteral("Ada");
        QVERIFY(looksDecayed(theirs));
    }
};

QTEST_MAIN(TestFileBadges)
#include "tst_filebadges.moc"
