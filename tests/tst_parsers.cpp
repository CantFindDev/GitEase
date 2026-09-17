#include "core/parsing/ProgressParser.h"
#include "core/parsing/VersionParser.h"

#include <QTest>

using namespace gitease::core;

class TestParsers : public QObject {
    Q_OBJECT
private slots:
    void gitVersion_data()
    {
        QTest::addColumn<QByteArray>("output");
        QTest::addColumn<QString>("expected");
        QTest::newRow("windows") << QByteArray("git version 2.53.0.windows.2\n") << QStringLiteral("2.53.0");
        QTest::newRow("apple") << QByteArray("git version 2.39.5 (Apple Git-154)\n") << QStringLiteral("2.39.5");
        QTest::newRow("linux") << QByteArray("git version 2.34.1\n") << QStringLiteral("2.34.1");
        QTest::newRow("garbage") << QByteArray("xcode-select: note: no developer tools") << QString();
    }

    void gitVersion()
    {
        QFETCH(QByteArray, output);
        QFETCH(QString, expected);
        QCOMPARE(parseGitVersion(output).toString(), expected);
    }

    void lfsVersion()
    {
        QCOMPARE(parseLfsVersion("git-lfs/3.7.1 (GitHub; windows amd64; go 1.25.1; git b84b3384)\n").toString(),
                 QStringLiteral("3.7.1"));
        QVERIFY(parseLfsVersion("git: 'lfs' is not a git command.").isNull());
    }

    void minimumVersionComparison()
    {
        QVERIFY(QVersionNumber(2, 24, 9) < kMinimumGitVersion);
        QVERIFY(!(parseGitVersion("git version 2.53.0.windows.2") < kMinimumGitVersion));
    }

    void progressLines_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<bool>("valid");
        QTest::addColumn<QString>("phase");
        QTest::addColumn<int>("percent");
        QTest::newRow("receiving") << QStringLiteral("Receiving objects:  45% (9/20), 1.2 MiB | 3 MiB/s")
                                   << true << QStringLiteral("Receiving objects") << 45;
        QTest::newRow("remote") << QStringLiteral("remote: Counting objects: 100% (20/20), done.")
                                << true << QStringLiteral("Counting objects") << 100;
        QTest::newRow("not progress") << QStringLiteral("Cloning into 'project'...") << false << QString() << 0;
        QTest::newRow("over 100") << QStringLiteral("Weird: 150%") << false << QString() << 0;
    }

    void progressLines()
    {
        QFETCH(QString, line);
        QFETCH(bool, valid);
        QFETCH(QString, phase);
        QFETCH(int, percent);
        const auto update = parseProgressLine(line);
        QCOMPARE(update.has_value(), valid);
        if (update) {
            QCOMPARE(update->phase, phase);
            QCOMPARE(update->percent, percent);
        }
    }
};

QTEST_GUILESS_MAIN(TestParsers)
#include "tst_parsers.moc"
