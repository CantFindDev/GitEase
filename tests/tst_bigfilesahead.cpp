#include "core/lfs/BigFilesAhead.h"
#include "core/lfs/LfsPointer.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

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

QByteArray pointer(const QByteArray &id, qint64 size)
{
    return "version https://git-lfs.github.com/spec/v1\noid sha256:" + id + "\nsize " + QByteArray::number(size) + '\n';
}

AheadFile file(const QString &path, const QString &id, qint64 bytes, bool present = false)
{
    return AheadFile{path, id, bytes, present};
}

const QByteArray kIdA = QByteArray(64, 'a');
const QByteArray kIdB = QByteArray(64, 'b');

} // namespace

class TestBigFilesAhead : public QObject {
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

    // ---- When to start ----

    void startsOnlyWhenAllowedAndThereIsSomethingNew()
    {
        AheadSituation situation;
        situation.newOnline = 2;
        QVERIFY(BigFilesAhead::shouldStart(situation));

        AheadSituation off = situation;
        off.enabled = false;
        QVERIFY(!BigFilesAhead::shouldStart(off));

        AheadSituation nothingNew = situation;
        nothingNew.newOnline = 0;
        QVERIFY(!BigFilesAhead::shouldStart(nothingNew));

        AheadSituation syncing = situation;
        syncing.syncing = true;
        QVERIFY(!BigFilesAhead::shouldStart(syncing));

        AheadSituation running = situation;
        running.running = true;
        QVERIFY(!BigFilesAhead::shouldStart(running));
    }

    void meteredWaitsUnlessAllowed()
    {
        AheadSituation situation;
        situation.newOnline = 1;
        situation.metered = true;
        QVERIFY(!BigFilesAhead::shouldStart(situation));
        situation.onMetered = true;
        QVERIFY(BigFilesAhead::shouldStart(situation));
    }

    // ---- Reading git ----

    void changedBlobsKeepsAddedAndChangedFilesOnly()
    {
        const QByteArray none(40, '0');
        const QByteArray one(40, '1');
        const QByteArray two(40, '2');
        QByteArray diff;
        diff += ":000000 100644 " + none + ' ' + one + " A" + '\0' + "art/Çatı kapağı.psd" + '\0';
        diff += ":100644 100755 " + two + ' ' + two + " M" + '\0' + "run.sh" + '\0';
        diff += ":100644 000000 " + one + ' ' + none + " D" + '\0' + "gone.psd" + '\0';
        diff += ":000000 120000 " + none + ' ' + two + " A" + '\0' + "link" + '\0';
        diff += ":000000 160000 " + none + ' ' + two + " A" + '\0' + "engine" + '\0';
        diff += ":000000 100644 " + none + ' ' + one + " A" + '\0' + "copy.psd" + '\0';

        const QHash<QString, QStringList> blobs = BigFilesAhead::changedBlobs(diff);
        QCOMPARE(blobs.size(), 2);
        QCOMPARE(blobs.value(QString::fromLatin1(one)), QStringList({QStringLiteral("art/Çatı kapağı.psd"), QStringLiteral("copy.psd")}));
        QCOMPARE(blobs.value(QString::fromLatin1(two)), QStringList({QStringLiteral("run.sh")}));
        QVERIFY(BigFilesAhead::changedBlobs("not git output").isEmpty());
    }

    void pointerSizedLeavesOutBigBlobsAndMissingOnes()
    {
        const QByteArray batch = QByteArray(40, '1') + " blob 130\n" + QByteArray(40, '2') + " blob 5000000\n"
            + QByteArray(40, '3') + " missing\n" + QByteArray(40, '4') + " blob 1024\n";
        QCOMPARE(BigFilesAhead::pointerSized(batch),
                 QStringList({QString::fromLatin1(QByteArray(40, '1')), QString::fromLatin1(QByteArray(40, '4'))}));
    }

    void pointersReadsBatchContents()
    {
        const QByteArray first = pointer(kIdA, 3000);
        const QByteArray text = "just a small text file\n";
        const QByteArray second = pointer(kIdB, 7);
        const QString blobA = QString(40, QLatin1Char('1'));
        const QString blobText = QString(40, QLatin1Char('2'));
        const QString blobB = QString(40, QLatin1Char('3'));
        QByteArray batch;
        batch += blobA.toLatin1() + " blob " + QByteArray::number(first.size()) + '\n' + first + '\n';
        batch += blobText.toLatin1() + " blob " + QByteArray::number(text.size()) + '\n' + text + '\n';
        batch += QByteArray(40, '9') + " missing\n";
        batch += blobB.toLatin1() + " blob " + QByteArray::number(second.size()) + '\n' + second + '\n';
        const QHash<QString, QStringList> blobs{
            {blobA, {QStringLiteral("a.psd"), QStringLiteral("again/a.psd")}},
            {blobText, {QStringLiteral("notes.txt")}},
            {blobB, {QStringLiteral("b.wav")}},
        };

        const QList<AheadFile> files = BigFilesAhead::pointers(batch, blobs);
        QCOMPARE(files, QList<AheadFile>({file(QStringLiteral("a.psd"), QString::fromLatin1(kIdA), 3000),
                                          file(QStringLiteral("again/a.psd"), QString::fromLatin1(kIdA), 3000),
                                          file(QStringLiteral("b.wav"), QString::fromLatin1(kIdB), 7)}));
        QCOMPARE(lfsPointerSize(first), std::optional<qint64>(3000));
        QVERIFY(!lfsPointerSize(text));
    }

    void peopleAreNamedOnceNewestFirst()
    {
        QCOMPARE(BigFilesAhead::people(QByteArray("Ada\0Mert\0Ada\0\0", 15)), QStringList({QStringLiteral("Ada"), QStringLiteral("Mert")}));
        QVERIFY(BigFilesAhead::people({}).isEmpty());
    }

    // ---- What to get ----

    void planSkipsWhatIsHereAndWhatIsTooBig()
    {
        const QString a = QString::fromLatin1(kIdA);
        const QString b = QString::fromLatin1(kIdB);
        const QList<AheadFile> files{file(QStringLiteral("art/cover.psd"), a, 100),
                                     file(QStringLiteral("art/again.psd"), a, 100),
                                     file(QStringLiteral("video/trailer.mov"), b, 5000),
                                     file(QStringLiteral("here.wav"), QString(64, QLatin1Char('c')), 10, true)};
        const AheadPlan plan = BigFilesAhead::plan(files, 1000);
        QCOMPARE(plan.files.size(), 2);
        QCOMPARE(plan.bytes, qint64(100)); // the same file under two names is downloaded once
        QCOMPARE(plan.tooBig.size(), 1);
        QCOMPARE(plan.exclude, QStringList({QStringLiteral("/video/trailer.mov")}));

        const AheadPlan unlimited = BigFilesAhead::plan(files, 0);
        QCOMPARE(unlimited.files.size(), 3);
        QVERIFY(unlimited.exclude.isEmpty());
        QCOMPARE(unlimited.bytes, qint64(5100));

        QVERIFY(BigFilesAhead::plan({file(QStringLiteral("here.wav"), a, 10, true)}, 0).isEmpty());
    }

    void aTooBigFileWithAnUnsayableNameStopsThePlan()
    {
        const QList<AheadFile> files{file(QStringLiteral("small.psd"), QString::fromLatin1(kIdA), 10),
                                     file(QStringLiteral("big, final.mov"), QString::fromLatin1(kIdB), 5000)};
        QVERIFY(BigFilesAhead::plan(files, 1000).isEmpty()); // excluding it isn't possible: get nothing
        QCOMPARE(BigFilesAhead::plan(files, 0).files.size(), 2); // no limit: its name doesn't matter
    }

    void excludePatternNamesOnePlainPath()
    {
        QCOMPARE(BigFilesAhead::excludePattern(QStringLiteral("Müzik/tema 1.wav")), QStringLiteral("/Müzik/tema 1.wav"));
        for (const QString &path : {QStringLiteral("a,b.psd"), QStringLiteral("*.psd"), QStringLiteral("why?.psd"),
                                    QStringLiteral("[draft].psd"), QStringLiteral("back\\slash.psd"), QStringLiteral("!important.psd"),
                                    QStringLiteral("#1.psd"), QStringLiteral(" space.psd"), QString()})
            QVERIFY2(BigFilesAhead::excludePattern(path).isEmpty(), qPrintable(path));
    }

    // ---- A real download from a local online copy ----

    void downloadsTeammatesBigFilesWithoutTouchingTheFolder()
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
        me.writeFile(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text\n");
        me.commitAll(QStringLiteral("First snapshot"));
        me.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), onlineUrl});
        me.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        me.git({QStringLiteral("branch"), QStringLiteral("-q"), QStringLiteral("--set-upstream-to=origin/main")});

        TempRepo teammate(QStringLiteral("takım arkadaşı"));
        teammate.git({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
        teammate.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), onlineUrl});
        teammate.git({QStringLiteral("fetch"), QStringLiteral("-q"), QStringLiteral("origin")});
        teammate.git({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard"), QStringLiteral("origin/main")});
        teammate.writeFile(QStringLiteral("art/Kapak resmi.psd"), QByteArray(4000, 'p'));
        teammate.writeFile(QStringLiteral("art/huge.psd"), QByteArray(9000, 'h'));
        teammate.commitAll(QStringLiteral("New pictures"));
        teammate.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        const QString cover = QString::fromUtf8(teammate.git({QStringLiteral("lfs"), QStringLiteral("ls-files"), QStringLiteral("--long")}));
        QVERIFY(cover.contains(QStringLiteral("Kapak resmi.psd")));

        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));
        runOk(service.checkOnline());
        QCOMPARE(service.state()->status().behindCount, 1);

        AheadPlan heard;
        QStringList people;
        bool started = false;
        runOk(service.downloadBigFilesAhead(5000, [&](const AheadPlan &plan, const QStringList &who) {
            started = true;
            heard = plan;
            people = who;
        }));
        QVERIFY(started);
        QCOMPARE(heard.files.size(), 1);
        QCOMPARE(heard.files.first().path, QStringLiteral("art/Kapak resmi.psd"));
        QCOMPARE(heard.tooBig.size(), 1);
        QCOMPARE(people.size(), 1);

        const QString store = QDir(me.root()).filePath(QStringLiteral(".git"));
        QVERIFY(QFileInfo::exists(lfsObjectPath(store, heard.files.first().id)));
        QVERIFY(!QFileInfo::exists(lfsObjectPath(store, heard.tooBig.first().id)));
        QVERIFY(!me.exists(QStringLiteral("art/Kapak resmi.psd"))); // the folder is left as it was
        QCOMPARE(service.state()->status().behindCount, 1);

        // The same online snapshot isn't looked at twice.
        started = false;
        runOk(service.downloadBigFilesAhead(5000, [&](const AheadPlan &, const QStringList &) { started = true; }));
        QVERIFY(!started);
        QVERIFY(!service.isDownloadingAhead());
    }

    void finishesAtOnceWhenNotOnline()
    {
        TempRepo me(QStringLiteral("proje"));
        QVERIFY(me.isValid());
        me.writeFile(QStringLiteral("a.txt"), "a\n");
        me.commitAll(QStringLiteral("First snapshot"));
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));

        // Not online: finishes at once, and nothing is left running.
        runOk(service.downloadBigFilesAhead(0, [](const AheadPlan &, const QStringList &) { QFAIL("nothing to get"); }));
        QVERIFY(!service.isDownloadingAhead());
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

QTEST_GUILESS_MAIN(TestBigFilesAhead)
#include "tst_bigfilesahead.moc"
