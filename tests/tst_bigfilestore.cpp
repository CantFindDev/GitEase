#include "core/lfs/BigFileStore.h"
#include "core/lfs/LfsPointer.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

bool lfsInstalled()
{
    QProcess process;
    process.start(TempRepo::gitPath(), {QStringLiteral("lfs"), QStringLiteral("version")});
    return process.waitForFinished(30000) && process.exitStatus() == QProcess::NormalExit
        && process.exitCode() == 0;
}

/// The big-file id git lfs gives `content`.
QString idOf(const QByteArray &content)
{
    return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
}

/// Commits everything with author and committer dates `daysAgo` days back.
void commitDated(const TempRepo &repo, const QString &message, int daysAgo)
{
    const QByteArray when = QDateTime::currentDateTime().addDays(-daysAgo).toString(Qt::ISODate).toLatin1();
    qputenv("GIT_AUTHOR_DATE", when);
    qputenv("GIT_COMMITTER_DATE", when);
    repo.commitAll(message);
    qunsetenv("GIT_AUTHOR_DATE");
    qunsetenv("GIT_COMMITTER_DATE");
}

const QString kIdA(64, QLatin1Char('a'));
const QString kIdB(64, QLatin1Char('b'));
const QString kIdC(64, QLatin1Char('c'));

} // namespace

class TestBigFileStore : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    // ---- Pure ----

    void windowCommitsTakeParentsToo()
    {
        const QByteArray one(40, '1'), two(40, '2'), three(40, '3');
        QCOMPARE(BigFileStore::windowCommits(one + ' ' + two + '\n' + two + ' ' + three + '\n' + three + '\n'),
                 QStringList({QString::fromLatin1(one), QString::fromLatin1(two), QString::fromLatin1(three)}));
        QCOMPARE(BigFileStore::ids(one + "\n\nnot an id\n" + two + " refs/heads/main\n"),
                 QStringList({QString::fromLatin1(one), QString::fromLatin1(two)}));
    }

    void indexBlobsReadsTheSavingList()
    {
        const QByteArray one(40, '1');
        const QByteArray two(40, '2');
        QByteArray index;
        index += "100644 " + one + " 0\tart/Çatı.psd" + '\0';
        index += "120000 " + two + " 0\tlink" + '\0';
        index += "160000 " + two + " 0\tengine" + '\0';
        index += "100755 " + two + " 0\trun.sh" + '\0';
        index += "100644 " + one + " 2\tclash.psd" + '\0';
        QCOMPARE(BigFileStore::indexBlobs(index), QStringList({QString::fromLatin1(one), QString::fromLatin1(two)}));
    }

    void planRemovesOnlyUploadedFilesNothingUses()
    {
        const QHash<QString, qint64> sizes{{kIdA, 100}, {kIdB, 50}, {kIdC, 20}};
        const QString d(64, QLatin1Char('d'));
        // A: uploaded, old → goes. B: uploaded but put aside here → stays, counted. C: never uploaded → stays.
        const StoreClearPlan plan = BigFileStore::plan(sizes, {kIdA, kIdB, d}, {}, {kIdB, kIdC});
        QCOMPARE(plan.remove, QStringList({kIdA})); // d isn't on disk
        QCOMPARE(plan.kept, 1);
        QCOMPARE(plan.bytes, qint64(100));
        QVERIFY(BigFileStore::plan(sizes, {kIdA}, {kIdA}, {}).isEmpty()); // a recent snapshot uses it
    }

    void isDueOnceAWeek()
    {
        const QDateTime now = QDateTime::currentDateTime();
        QVERIFY(BigFileStore::isDue(true, {}, now));
        QVERIFY(!BigFileStore::isDue(false, {}, now));
        QVERIFY(!BigFileStore::isDue(true, now.addDays(-3), now));
        QVERIFY(BigFileStore::isDue(true, now.addDays(-7), now));
        QVERIFY(BigFileStore::isDue(true, now.addDays(2), now)); // a clock that was wrong
    }

    // ---- A real store ----

    void clearsOnlyOlderUploadedFiles()
    {
        if (!lfsInstalled())
            QSKIP("git-lfs is not installed");

        QTemporaryDir onlineDir;
        QVERIFY(onlineDir.isValid());
        const QString onlineUrl = QDir(onlineDir.path()).filePath(QStringLiteral("çevrimiçi kopya.git"));
        TempRepo me(QStringLiteral("yerel proje"));
        QVERIFY(me.isValid());
        me.git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), onlineUrl});
        me.git({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
        me.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), onlineUrl});
        me.writeFile(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text\n");

        const QByteArray old(3000, 'o');
        const QByteArray current(3000, 'c');
        const QByteArray unsent(3000, 'u');
        const QByteArray aside(3000, 'a');
        const QByteArray oldBack(3000, 'b');
        me.writeFile(QStringLiteral("art/Kapak.psd"), old);
        me.writeFile(QStringLiteral("art/Arka.psd"), oldBack);
        commitDated(me, QStringLiteral("Old cover"), 60);
        me.writeFile(QStringLiteral("art/Kapak.psd"), current);
        me.writeFile(QStringLiteral("art/Arka.psd"), current);
        commitDated(me, QStringLiteral("New cover"), 30); // the old one stopped being current a month ago
        me.writeFile(QStringLiteral("notes.txt"), "recent\n");
        commitDated(me, QStringLiteral("Recent words"), 1);
        me.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        me.writeFile(QStringLiteral("art/Yeni.psd"), unsent);
        me.commitAll(QStringLiteral("Not uploaded yet")); // only here

        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));
        // Put-aside work holding a big file only this computer has.
        me.writeFile(QStringLiteral("art/Taslak.psd"), aside);
        me.writeFile(QStringLiteral("art/Arka.psd"), oldBack); // the old back cover, uploaded long ago, put aside again
        runOk(service.refreshStatus());
        runOk(service.putAside());
        QVERIFY(!me.exists(QStringLiteral("art/Taslak.psd")));

        const QString store = QDir(me.root()).filePath(QStringLiteral(".git"));
        for (const QByteArray &content : {old, oldBack, current, unsent, aside})
            QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(content))));

        BigFileSpace measured;
        runOk(service.loadBigFileSpace(14, [&](const BigFileSpace &space) { measured = space; }));
        QVERIFY(measured.available);
        QCOMPARE(measured.totalBytes, qint64(5 * 3000));
        QCOMPARE(measured.clearableFiles, 1);
        QCOMPARE(measured.clearableBytes, qint64(3000));
        QCOMPARE(measured.keptForWork, 1);

        BigFileSpace cleared;
        runOk(service.clearOldBigFiles(14, false, [&](const BigFileSpace &space) { cleared = space; }));
        QCOMPARE(cleared.clearedBytes, qint64(3000));
        QVERIFY(cleared.lastCleared.isValid());
        QVERIFY(!QFileInfo::exists(lfsObjectPath(store, idOf(old))));
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(current))));
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(unsent))));
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(aside))));
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(oldBack))));

        // Weekly: just done, so not again.
        bool reported = false;
        runOk(service.clearOldBigFiles(14, true, [&](const BigFileSpace &) { reported = true; }));
        QVERIFY(!reported);

        // The old snapshot's file comes back when it is needed.
        me.git({QStringLiteral("lfs"), QStringLiteral("fetch"), QStringLiteral("origin"), QStringLiteral("HEAD~3")});
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, idOf(old))));
    }

    void notOnlineKeepsEverything()
    {
        if (!lfsInstalled())
            QSKIP("git-lfs is not installed");
        TempRepo me(QStringLiteral("proje"));
        me.git({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
        me.writeFile(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text\n");
        me.writeFile(QStringLiteral("a.psd"), QByteArray(2000, 'x'));
        commitDated(me, QStringLiteral("Old"), 90);
        me.writeFile(QStringLiteral("a.psd"), QByteArray(2000, 'y'));
        me.commitAll(QStringLiteral("New"));
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));

        BigFileSpace measured;
        runOk(service.loadBigFileSpace(14, [&](const BigFileSpace &space) { measured = space; }));
        QVERIFY(!measured.available);
        QCOMPARE(measured.totalBytes, qint64(4000));
        QCOMPARE(measured.clearableBytes, qint64(0));
        runOk(service.clearOldBigFiles(14, false));
        QVERIFY(QFileInfo::exists(lfsObjectPath(QDir(me.root()).filePath(QStringLiteral(".git")), idOf(QByteArray(2000, 'x')))));
    }

private:
    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
};

QTEST_GUILESS_MAIN(TestBigFileStore)
#include "tst_bigfilestore.moc"
