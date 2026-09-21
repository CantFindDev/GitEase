#include "core/fs/FileSystemProbe.h"
#include "core/fs/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

class TestPathUtils : public QObject {
    Q_OBJECT
private slots:
    void absolutePathKeepsSpacesAndNonAscii()
    {
        const QString root = QDir::cleanPath(QDir::tempPath() + QStringLiteral("/Proje Klasörü"));
        QCOMPARE(PathUtils::absolutePath(root, QStringLiteral("Çizimler/ana taslak.psd")),
                 root + QStringLiteral("/Çizimler/ana taslak.psd"));
    }

    void shortPathReadsAtAGlance()
    {
        const QString sep = QDir::separator();
        // The home folder is where most projects are, and the person's own user name adds nothing.
        const QString inHome = QDir::cleanPath(QDir::homePath() + QStringLiteral("/Documents/GitEase/book"));
        QCOMPARE(PathUtils::shortPath(inHome),
                 QStringLiteral("~") + sep + QStringLiteral("…") + sep + QStringLiteral("GitEase")
                     + sep + QStringLiteral("book"));

        // Short enough already: nothing is taken out.
        const QString shallow = QDir::cleanPath(QDir::homePath() + QStringLiteral("/book"));
        QCOMPARE(PathUtils::shortPath(shallow), QStringLiteral("~") + sep + QStringLiteral("book"));

        // Outside home the start is kept, because it says which disk this is.
        QCOMPARE(PathUtils::shortPath(QStringLiteral("D:/work/studio/projects/cover art")),
                 QStringLiteral("D:") + sep + QStringLiteral("…") + sep + QStringLiteral("projects")
                     + sep + QStringLiteral("cover art"));

        // How many folders to keep on the end is the caller's to choose.
        QCOMPARE(PathUtils::shortPath(QStringLiteral("D:/work/studio/projects/cover art"), 1),
                 QStringLiteral("D:") + sep + QStringLiteral("…") + sep + QStringLiteral("cover art"));

        QCOMPARE(PathUtils::shortPath(QString()), QString());
    }

    void caseOnlyRename_data()
    {
        QTest::addColumn<QString>("from");
        QTest::addColumn<QString>("to");
        QTest::addColumn<bool>("expected");
        QTest::newRow("ascii") << QStringLiteral("readme.md") << QStringLiteral("README.md") << true;
        QTest::newRow("turkish") << QStringLiteral("çizim.psd") << QStringLiteral("Çizim.psd") << true;
        QTest::newRow("folder") << QStringLiteral("art/logo.png") << QStringLiteral("Art/logo.png") << true;
        QTest::newRow("identical") << QStringLiteral("a.txt") << QStringLiteral("a.txt") << false;
        QTest::newRow("real rename") << QStringLiteral("a.txt") << QStringLiteral("b.txt") << false;
    }

    void caseOnlyRename()
    {
        QFETCH(QString, from);
        QFETCH(QString, to);
        QFETCH(bool, expected);
        QCOMPARE(PathUtils::isCaseOnlyRename(from, to), expected);
    }

    void caseCollisionsAreGrouped()
    {
        const QStringList paths{QStringLiteral("Art/Logo.png"), QStringLiteral("notes.txt"),
                                QStringLiteral("art/logo.png"), QStringLiteral("Çizim.psd"),
                                QStringLiteral("çizim.psd"), QStringLiteral("Art/Logo.png")};
        const QList<QStringList> collisions = PathUtils::caseOnlyCollisions(paths);
        QCOMPARE(collisions.size(), 2);
        QCOMPARE(collisions.at(0), (QStringList{QStringLiteral("Art/Logo.png"), QStringLiteral("art/logo.png")}));
        QCOMPARE(collisions.at(1), (QStringList{QStringLiteral("Çizim.psd"), QStringLiteral("çizim.psd")}));
    }

    void noCollisionsForDistinctNames()
    {
        QVERIFY(PathUtils::caseOnlyCollisions({QStringLiteral("a.txt"), QStringLiteral("b.txt")}).isEmpty());
    }

    void pathLimit()
    {
        const QString base = QDir::tempPath();
        const QString shortPath = base + QStringLiteral("/a.txt");
        const QString longPath = base + QLatin1Char('/') + QString(300, QLatin1Char('x'));
        QVERIFY(!PathUtils::exceedsPathLimit(shortPath, 260));
        QVERIFY(PathUtils::exceedsPathLimit(longPath, 260));
        QVERIFY(!PathUtils::exceedsPathLimit(longPath, 0)); // no limit on this platform
    }

    void sameOrInside()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString root = temp.filePath(QStringLiteral("proje ğ"));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/alt klasör")));
        QVERIFY(PathUtils::isSameOrInside(root, root));
        QVERIFY(PathUtils::isSameOrInside(root + QStringLiteral("/alt klasör"), root));
        QVERIFY(!PathUtils::isSameOrInside(temp.path(), root));
    }

    void fileSystemProbeMatchesRealBehaviour()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile probe(temp.filePath(QStringLiteral("Probe.txt")));
        QVERIFY(probe.open(QIODevice::WriteOnly));
        probe.close();

        // Whatever this disk is, the probe must agree with a direct lookup using the other case.
        const bool expectedSensitive = !QFile::exists(temp.filePath(QStringLiteral("pROBE.TXT")));
        const auto detected = FileSystemProbe::isCaseSensitive(temp.path());
        QVERIFY(detected.has_value());
        QCOMPARE(*detected, expectedSensitive);
    }

    void fileSystemProbeWithoutLetters()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile probe(temp.filePath(QStringLiteral("123")));
        QVERIFY(probe.open(QIODevice::WriteOnly));
        probe.close();
        QVERIFY(!FileSystemProbe::isCaseSensitive(temp.path()).has_value());
    }
};

QTEST_GUILESS_MAIN(TestPathUtils)
#include "tst_pathutils.moc"
