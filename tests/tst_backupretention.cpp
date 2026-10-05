#include "core/safety/BackupRetention.h"

#include <QTest>

using namespace gitease::core;

namespace {

/// A safety backup named so that a later `stamp` sorts as newer, as SafetyPoints names them.
PutAsideEntry backup(const QString &stamp, const QString &id)
{
    PutAsideEntry entry;
    entry.kind = PutAsideEntry::Kind::Backup;
    entry.ref = QStringLiteral("refs/gitease/backup/") + stamp + QStringLiteral("-a1b2-discard");
    entry.id = id;
    entry.baseId = QStringLiteral("base");
    return entry;
}

/// Sizes for `toForget`, newest first.
QList<BackupSize> sized(const QList<qint64> &bytes)
{
    QList<BackupSize> sizes;
    for (qsizetype i = 0; i < bytes.size(); ++i)
        sizes.append({backup(QStringLiteral("2026100%1").arg(9 - i), QStringLiteral("id%1").arg(i)), bytes[i]});
    return sizes;
}

/// The ids of `entries`, in order.
QStringList ids(const QList<PutAsideEntry> &entries)
{
    QStringList result;
    for (const PutAsideEntry &entry : entries)
        result.append(entry.id);
    return result;
}

} // namespace

class TestBackupRetention : public QObject {
    Q_OBJECT
private slots:
    void onlyBackupsNewestFirst()
    {
        PutAsideEntry aside = backup(QStringLiteral("20261003"), QStringLiteral("aside"));
        aside.kind = PutAsideEntry::Kind::PutAside;
        aside.ref = QStringLiteral("refs/gitease/aside/20261003-a1b2-switch");
        const QList<PutAsideEntry> entries{backup(QStringLiteral("20261001"), QStringLiteral("old")), aside,
                                           backup(QStringLiteral("20261002"), QStringLiteral("new"))};
        QCOMPARE(ids(BackupRetention::backupsNewestFirst(entries)), (QStringList{QStringLiteral("new"), QStringLiteral("old")}));
    }

    void diffTreeInputPairsEachBackupWithItsBase()
    {
        PutAsideEntry noBase = backup(QStringLiteral("1"), QStringLiteral("c2"));
        noBase.baseId.clear();
        QCOMPARE(BackupRetention::diffTreeInput({backup(QStringLiteral("2"), QStringLiteral("c1")), noBase}),
                 QByteArray("c1 base\nc2\n"));
    }

    void readsTheObjectsEachBackupHoldsEvenWhenAPathLooksLikeAHeader()
    {
        const QByteArray zero(40, '0');
        const QByteArray withNuls = QByteArray("c1") + '\0'
                                    + ":100644 100644 1111111111111111111111111111111111111111 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa M" + '\0' + "edited.txt" + '\0'
                                    + ":100644 000000 2222222222222222222222222222222222222222 " + zero + " D" + '\0' + "gone.txt" + '\0'
                                    + "c2" + '\0'
                                    + ":000000 100644 " + zero + " bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb A" + '\0' + "c1" + '\0';
        const QHash<QString, QStringList> held = BackupRetention::parseHeldObjects(withNuls);
        QCOMPARE(held.value(QStringLiteral("c1")), QStringList{QString(40, QLatin1Char('a'))});
        QCOMPARE(held.value(QStringLiteral("c2")), QStringList{QString(40, QLatin1Char('b'))});
        QCOMPARE(held.size(), 2);
    }

    void readsObjectSizes()
    {
        const QHash<QString, qint64> sizes = BackupRetention::parseObjectSizes("aaaa 120\nbbbb missing\ncccc 7\n");
        QCOMPARE(sizes.value(QStringLiteral("aaaa")), 120);
        QCOMPARE(sizes.value(QStringLiteral("cccc")), 7);
        QVERIFY(!sizes.contains(QStringLiteral("bbbb")));
    }

    void aSharedFileCountsForTheNewerBackupOnly()
    {
        const QList<PutAsideEntry> backups{backup(QStringLiteral("2"), QStringLiteral("new")), backup(QStringLiteral("1"), QStringLiteral("old"))};
        const QHash<QString, QStringList> held{{QStringLiteral("new"), {QStringLiteral("x"), QStringLiteral("y")}},
                                               {QStringLiteral("old"), {QStringLiteral("y"), QStringLiteral("z")}}};
        const QHash<QString, qint64> sizes{{QStringLiteral("x"), 10}, {QStringLiteral("y"), 100}, {QStringLiteral("z"), 1}};
        const QList<BackupSize> attributed = BackupRetention::attributeSizes(backups, held, sizes);
        QCOMPARE(attributed.size(), 2);
        QCOMPARE(attributed[0].bytes, 110);
        QCOMPARE(attributed[1].bytes, 1);
        QCOMPARE(BackupRetention::usage(attributed), (BackupUsage{2, 111}));
    }

    void forgetsTheOldestBeyondTheCount()
    {
        const QList<BackupSize> sizes = sized({1, 1, 1, 1});
        QCOMPARE(ids(BackupRetention::toForget(sizes, {2, 0})), (QStringList{QStringLiteral("id2"), QStringLiteral("id3")}));
        QVERIFY(BackupRetention::toForget(sizes, {4, 0}).isEmpty());
    }

    void onceOverTheSizeEveryOlderOneGoesEvenIfItWouldFit()
    {
        const QList<BackupSize> sizes = sized({40, 40, 10, 5});
        QCOMPARE(ids(BackupRetention::toForget(sizes, {50, 60})),
                 (QStringList{QStringLiteral("id1"), QStringLiteral("id2"), QStringLiteral("id3")}));
        QVERIFY(BackupRetention::toForget(sizes, {50, 0}).isEmpty());
    }

    void theNewestIsKeptEvenWhenItAloneIsTooBig()
    {
        const QList<BackupSize> sizes = sized({500, 1});
        QCOMPARE(ids(BackupRetention::toForget(sizes, {50, 100})), QStringList{QStringLiteral("id1")});
        QVERIFY(BackupRetention::toForget(sized({500}), {1, 100}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestBackupRetention)
#include "tst_backupretention.moc"
