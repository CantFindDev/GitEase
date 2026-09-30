#include "core/parsing/LogParser.h"

#include <QTest>

using namespace gitease::core;

namespace {

const QByteArray kA = QByteArray(40, 'a');
const QByteArray kB = QByteArray(40, 'b');
const QByteArray kC = QByteArray(40, 'c');

QByteArray record(const QByteArray &id, const QByteArray &parents, const QByteArray &name, qint64 time,
                  const QByteArray &body)
{
    return id + '\x1f' + parents + '\x1f' + name + '\x1f' + name.toLower().replace(' ', '.') + "@example.com" + '\x1f'
           + QByteArray::number(time) + '\x1f' + body;
}

} // namespace

class TestLogParser : public QObject {
    Q_OBJECT
private slots:
    void followPathsGiveEachSnapshotItsName()
    {
        const auto record = [](const QByteArray &id, const QList<QByteArray> &fields) {
            QByteArray bytes = QByteArray(1, '\x01') + id + QByteArray(1, '\0') + QByteArray(1, '\n');
            for (const QByteArray &field : fields)
                bytes += field + QByteArray(1, '\0');
            return bytes;
        };
        const QByteArray a(40, 'a');
        const QByteArray b(40, 'b');
        const QByteArray output = record(a, {"M", "new name.txt"}) + record(b, {"R100", "old.txt", "new name.txt"})
                                  + record(QByteArray(40, 'c'), {"A", "old.txt"});
        const auto paths = parseFollowPaths(output);
        QVERIFY(paths.has_value());
        QCOMPARE(paths->value(QString::fromLatin1(a)), QStringLiteral("new name.txt"));
        QCOMPARE(paths->value(QString::fromLatin1(b)), QStringLiteral("new name.txt"));
        QCOMPARE(paths->value(QStringLiteral("c").repeated(40)), QStringLiteral("old.txt"));
        QVERIFY(!parseFollowPaths(record("short", {"M", "x"})).has_value());
    }

    void snapshotsWithMultilineDescriptionsAndMerges()
    {
        const QByteArray output = record(kC, kA + ' ' + kB, "Merge Bot", 1758100000, "Merge branch 'cover-ideas'\n") + '\0'
                                  + '\n' + record(kB, kA, QStringLiteral("Ayşe Yılmaz").toUtf8(), 1758090000,
                                                  QStringLiteral("Kapak rengi\n\nTuruncu daha iyi görünüyor.\n").toUtf8())
                                  + '\0';
        const auto snapshots = parseLog(output);
        QVERIFY(snapshots.has_value());
        QCOMPARE(snapshots->size(), 2);

        const Snapshot &merge = snapshots->at(0);
        QCOMPARE(merge.id, QString::fromLatin1(kC));
        QCOMPARE(merge.parents, (QStringList{QString::fromLatin1(kA), QString::fromLatin1(kB)}));
        QVERIFY(merge.isMerge());
        QCOMPARE(merge.subject, QStringLiteral("Merge branch 'cover-ideas'"));
        QCOMPARE(merge.when, QDateTime::fromSecsSinceEpoch(1758100000));

        const Snapshot &normal = snapshots->at(1);
        QCOMPARE(normal.authorName, QStringLiteral("Ayşe Yılmaz"));
        QCOMPARE(normal.subject, QStringLiteral("Kapak rengi"));
        QCOMPARE(normal.description, QStringLiteral("Kapak rengi\n\nTuruncu daha iyi görünüyor."));
        QCOMPARE(normal.shortId(), QStringLiteral("bbbbbbb"));
    }

    void firstSnapshotHasNoParents()
    {
        const auto snapshots = parseLog(record(kA, "", "Sam", 1, "First snapshot\n") + '\0');
        QVERIFY(snapshots.has_value());
        QVERIFY(snapshots->first().parents.isEmpty());
    }

    void malformedLogIsRejected()
    {
        QVERIFY(!parseLog("not a log").has_value());
        QVERIFY(!parseLog(record("abc", "", "Sam", 1, "short id") + '\0').has_value());
        QVERIFY(!parseLog(record(kA, "", "Sam", 1, "x").replace("\x1f" "1\x1f", "\x1fnot-a-time\x1f") + '\0').has_value());
    }

    void nameStatusKinds()
    {
        QByteArray output;
        for (const QByteArray &token : QList<QByteArray>{"M", "chapters/chapter 1.txt", "A", QStringLiteral("çizimler/yeni.png").toUtf8(),
                                                         "D", "old.txt", "R087", "old name.txt", "new name.txt",
                                                         "C075", "template.txt", "copy.txt", "T", "link"}) {
            output += token;
            output += '\0';
        }
        const auto files = parseNameStatus(output);
        QVERIFY(files.has_value());
        QCOMPARE(files->size(), 6);
        QCOMPARE(files->at(0).path, QStringLiteral("chapters/chapter 1.txt"));
        QCOMPARE(files->at(0).kind, ChangeKind::Modified);
        QCOMPARE(files->at(1).path, QStringLiteral("çizimler/yeni.png"));
        QCOMPARE(files->at(1).kind, ChangeKind::New);
        QCOMPARE(files->at(2).kind, ChangeKind::Deleted);
        QCOMPARE(files->at(3).kind, ChangeKind::Renamed);
        QCOMPARE(files->at(3).originalPath, QStringLiteral("old name.txt"));
        QCOMPARE(files->at(3).path, QStringLiteral("new name.txt"));
        QCOMPARE(files->at(4).kind, ChangeKind::New);
        QCOMPARE(files->at(4).path, QStringLiteral("copy.txt"));
        QCOMPARE(files->at(5).kind, ChangeKind::Modified);
    }

    void malformedNameStatusIsRejected()
    {
        QVERIFY(!parseNameStatus(QByteArray("M\0", 2)).has_value());          // path missing
        QVERIFY(!parseNameStatus(QByteArray("R100\0only-one\0", 14)).has_value());
        QVERIFY(!parseNameStatus(QByteArray("U\0conflict.txt\0", 15)).has_value());
        QVERIFY(parseNameStatus(QByteArray()).has_value());                    // no changes is fine
    }

    void versionTips()
    {
        const QByteArray output = QByteArray("main") + '\0' + kA + '\n' + QStringLiteral("kapak-fikirleri").toUtf8() + '\0' + kB + '\n';
        const QList<VersionTip> tips = parseVersionTips(output);
        QCOMPARE(tips.size(), 2);
        QCOMPARE(tips.at(0), (VersionTip{QStringLiteral("main"), QString::fromLatin1(kA)}));
        QCOMPARE(tips.at(1).name, QStringLiteral("kapak-fikirleri"));
    }
};

QTEST_GUILESS_MAIN(TestLogParser)
#include "tst_logparser.moc"
