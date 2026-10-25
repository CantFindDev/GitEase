#include "core/coordination/AutoReserve.h"
#include "core/local/ProjectConfig.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

FileLock lockOn(const QString &path, bool mine, const QString &owner = QStringLiteral("ada"))
{
    FileLock lock;
    lock.id = path;
    lock.path = path;
    lock.owner = owner;
    lock.mine = mine;
    return lock;
}

const QStringList kBig{QStringLiteral("*.psd"), QStringLiteral("*.fbx")};

} // namespace

class TestAutoReserve : public QObject {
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

    void reservesChangedBigFilesHistoryHas()
    {
        const QList<FileChange> files{
            {QStringLiteral("art/Kapak.psd"), QString(), ChangeKind::Modified},
            {QStringLiteral("art/Yeni.psd"), QString(), ChangeKind::New},            // only here
            {QStringLiteral("models/Ağaç.fbx"), QString(), ChangeKind::Deleted},
            {QStringLiteral("art/Arka 2.PSD"), QStringLiteral("art/Arka.psd"), ChangeKind::Renamed},
            {QStringLiteral("notes.txt"), QString(), ChangeKind::Modified},         // not a big-file kind
            {QStringLiteral("art/Tutulan.psd"), QString(), ChangeKind::Modified},   // someone holds it
            {QStringLiteral("art/Benim.psd"), QString(), ChangeKind::Modified},     // already mine
            {QStringLiteral("art/Denendi.psd"), QString(), ChangeKind::Modified},   // tried already
        };
        const QList<FileLock> locks{lockOn(QStringLiteral("art/Tutulan.psd"), false), lockOn(QStringLiteral("art/Benim.psd"), true)};
        const QStringList paths = AutoReserve::toReserve(files, kBig, {}, QStringLiteral("main"), locks,
                                                         {QStringLiteral("art/Denendi.psd")});
        QCOMPARE(paths, QStringList({QStringLiteral("art/Kapak.psd"), QStringLiteral("models/Ağaç.fbx"), QStringLiteral("art/Arka.psd")}));
    }

    void settingsTurnItOff()
    {
        const QList<FileChange> files{
            {QStringLiteral("Assets/Level.unity"), QString(), ChangeKind::Modified},
            {QStringLiteral("Renders/shot.psd"), QString(), ChangeKind::Modified},
            {QStringLiteral("art/a.psd"), QString(), ChangeKind::Modified},
        };
        ProjectConfig::AutoReserve settings;
        QCOMPARE(AutoReserve::toReserve(files, kBig, settings, QStringLiteral("main"), {}, {}),
                 QStringList({QStringLiteral("Renders/shot.psd"), QStringLiteral("art/a.psd")}));
        settings.textKinds = true;
        settings.skippedFolders = {QStringLiteral("/renders/")};
        QCOMPARE(AutoReserve::toReserve(files, kBig, settings, QStringLiteral("main"), {}, {}),
                 QStringList({QStringLiteral("Assets/Level.unity"), QStringLiteral("art/a.psd")}));
        settings.offVersions = {QStringLiteral("release/*")};
        QVERIFY(AutoReserve::toReserve(files, kBig, settings, QStringLiteral("release/1.0"), {}, {}).isEmpty());
        QVERIFY(!AutoReserve::toReserve(files, kBig, settings, QStringLiteral("release/1.0/fix"), {}, {}).isEmpty());
        QVERIFY(!AutoReserve::toReserve(files, kBig, settings, QStringLiteral("main"), {}, {}).isEmpty());
        settings.enabled = false;
        QVERIFY(AutoReserve::toReserve(files, kBig, settings, QStringLiteral("main"), {}, {}).isEmpty());
        QVERIFY(AutoReserve::toReserve(files, {}, {}, QStringLiteral("main"), {}, {}).isEmpty()); // no big-file kinds
    }

    void givesBackOnlyOwnFinishedOnes()
    {
        const QStringList record{QStringLiteral("a.psd"), QStringLiteral("b.psd"), QStringLiteral("c.psd"), QStringLiteral("old.psd")};
        const QList<FileLock> locks{lockOn(QStringLiteral("a.psd"), true), lockOn(QStringLiteral("b.psd"), true),
                                    lockOn(QStringLiteral("c.psd"), false), lockOn(QStringLiteral("hand.psd"), true)};
        // b still has an unsaved change (under its new name); c is someone else's now; hand.psd was reserved by hand.
        const QList<FileChange> files{{QStringLiteral("b2.psd"), QStringLiteral("b.psd"), ChangeKind::Renamed}};
        QCOMPARE(AutoReserve::toGiveBack(record, locks, files), QStringList({QStringLiteral("a.psd")}));
        QCOMPARE(AutoReserve::stillHeld(record, locks), QStringList({QStringLiteral("a.psd"), QStringLiteral("b.psd")}));
        QCOMPARE(AutoReserve::stillHeld(record, {}), record); // the list wasn't read: keep everything
    }

    void recordAndSettingsRoundTrip()
    {
        const QStringList paths{QStringLiteral("art/Çatı.psd"), QStringLiteral("b.fbx")};
        QCOMPARE(AutoReserve::readRecord(AutoReserve::record(paths)), paths);
        QVERIFY(AutoReserve::readRecord("not json").isEmpty());

        QCOMPARE(ProjectConfig::autoReserve({}), ProjectConfig::AutoReserve{}); // on, big files only
        ProjectConfig::AutoReserve chosen;
        chosen.enabled = false;
        chosen.textKinds = true;
        chosen.offVersions = {QStringLiteral("release/*")};
        chosen.skippedFolders = {QStringLiteral("Renders")};
        const QByteArray json = ProjectConfig::withAutoReserve(ProjectConfig::withMainFile({}, QStringLiteral("a.blend")), chosen);
        QCOMPARE(ProjectConfig::autoReserve(json), chosen);
        QCOMPARE(ProjectConfig::mainFile(json), std::optional<QString>(QStringLiteral("a.blend")));

        // One person turns it off while another adds a folder: both changes stay.
        ProjectConfig::AutoReserve off;
        off.enabled = false;
        ProjectConfig::AutoReserve folder;
        folder.skippedFolders = {QStringLiteral("Temp")};
        const QByteArray base = ProjectConfig::withAutoReserve({}, {});
        const QByteArray together = ProjectConfig::merged(base, ProjectConfig::withAutoReserve(base, off),
                                                          ProjectConfig::withAutoReserve(base, folder));
        QVERIFY(!ProjectConfig::autoReserve(together).enabled);
        QCOMPARE(ProjectConfig::autoReserve(together).skippedFolders, QStringList({QStringLiteral("Temp")}));
    }

    // ---- A real folder ----

    void putsAsideOnlyTheNamedFiles()
    {
        TempRepo me(QStringLiteral("yerel proje"));
        QVERIFY(me.isValid());
        me.writeFile(QStringLiteral("art/Kapak.psd"), "one");
        me.writeFile(QStringLiteral("Çizim notları.txt"), "one");
        me.commitAll(QStringLiteral("First"));
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));
        me.writeFile(QStringLiteral("art/Kapak.psd"), "mine");
        me.writeFile(QStringLiteral("Çizim notları.txt"), "two");
        runOk(service.refreshStatus());

        runOk(service.putAsideFiles({QStringLiteral("art/Kapak.psd")}));
        QCOMPARE(me.readFile(QStringLiteral("art/Kapak.psd")), QByteArray("one"));
        QCOMPARE(me.readFile(QStringLiteral("Çizim notları.txt")), QByteArray("two"));
        QVERIFY(!me.git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/aside/")}).trimmed().isEmpty());
    }

    // Needs a lock server: GITEASE_TEST_LOCK_URL=http://127.0.0.1:8099 (any LFS lock server that
    // answers --verify, such as a small local one).
    void reservesAndGivesBackWithALockServer()
    {
        const QString lockUrl = qEnvironmentVariable("GITEASE_TEST_LOCK_URL");
        if (lockUrl.isEmpty())
            QSKIP("GITEASE_TEST_LOCK_URL is not set");

        QTemporaryDir onlineDir;
        QVERIFY(onlineDir.isValid());
        const QString onlineUrl = QDir(onlineDir.path()).filePath(QStringLiteral("çevrimiçi.git"));
        TempRepo me(QStringLiteral("yerel proje"));
        me.git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), onlineUrl});
        me.git({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
        me.git({QStringLiteral("config"), QStringLiteral("lfs.url"), lockUrl});
        me.git({QStringLiteral("config"), QStringLiteral("lfs.locksverify"), QStringLiteral("false")});
        me.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), onlineUrl});
        me.writeFile(QStringLiteral(".gitattributes"), "*.psd filter=lfs diff=lfs merge=lfs -text\n");
        me.writeFile(QStringLiteral("art/Kapak.psd"), "one");
        me.writeFile(QStringLiteral("art/Eski.psd"), "old");
        me.writeFile(QStringLiteral("art/Elle.psd"), "hand");
        me.commitAll(QStringLiteral("First"));
        // --no-verify: the lock server stores no big files, so the upload of them is left out.
        me.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("--no-verify"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});

        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));
        runOk(service.lockFile(QStringLiteral("art/Elle.psd"))); // by hand
        me.writeFile(QStringLiteral("art/Kapak.psd"), "two");
        QFile::remove(me.path(QStringLiteral("art/Eski.psd")));
        me.writeFile(QStringLiteral("art/Elle.psd"), "hand two");
        runOk(service.refreshStatus());
        runOk(service.reserveChangedFiles());
        const auto mine = [&service] {
            QStringList paths;
            for (const FileLock &lock : service.state()->locks()) {
                if (lock.mine)
                    paths.append(lock.path);
            }
            paths.sort();
            return paths;
        };
        QCOMPARE(mine(), QStringList({QStringLiteral("art/Elle.psd"), QStringLiteral("art/Eski.psd"), QStringLiteral("art/Kapak.psd")}));

        // Saved and uploaded: what GitEase reserved by itself goes back, the one reserved by hand stays.
        me.commitAll(QStringLiteral("Second"));
        me.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("--no-verify"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        runOk(service.refreshStatus());
        runOk(service.giveBackAutoReserved());
        QCOMPARE(mine(), QStringList({QStringLiteral("art/Elle.psd")}));
        runOk(service.unlockFile(QStringLiteral("art/Elle.psd")));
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

QTEST_GUILESS_MAIN(TestAutoReserve)
#include "tst_autoreserve.moc"
