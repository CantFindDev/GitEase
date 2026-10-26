#include "core/coordination/OtherVersionChanges.h"
#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

const QDateTime kNow = QDateTime(QDate(2026, 10, 26), QTime(12, 0), QTimeZone::UTC);

OtherVersionChanges::Source source(const QString &version, const QString &ref, int daysAgo)
{
    return {version, ref, kNow.addDays(-daysAgo)};
}

OtherVersionChange change(const QString &path, const QString &version, int hoursAgo, bool online = false)
{
    return {path, version, QStringLiteral("Ada"), kNow.addSecs(-hoursAgo * 3600), 0, online};
}

} // namespace

// Files changed lately in other versions (docs/17 TA-5): which versions are read, git's output,
// the warning and what is remembered, then a real project with a version here and one only online.
class TestOtherVersionChanges : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    // ---- Pure ----

    void looksAtRecentOtherVersionsOnly()
    {
        const QList<OtherVersionChanges::Source> candidates{
            source(QStringLiteral("main"), QStringLiteral("refs/heads/main"), 0),                    // the current one
            source(QStringLiteral("ending-b"), QStringLiteral("refs/heads/ending-b"), 2),
            source(QStringLiteral("ending-b"), QStringLiteral("refs/remotes/origin/ending-b"), 1),   // its online copy too
            source(QStringLiteral("release/1"), QStringLiteral("refs/remotes/origin/release/1"), 1), // skipped
            source(QStringLiteral("eski"), QStringLiteral("refs/heads/eski"), 30),                   // too old
        };
        ProjectConfig::OtherVersions settings;
        settings.skippedVersions = {QStringLiteral("release/*")};
        const QList<OtherVersionChanges::Source> read = OtherVersionChanges::toLookAt(candidates, QStringLiteral("main"), settings, kNow);
        QCOMPARE(read.size(), 2);
        QCOMPARE(read.at(0).ref, QStringLiteral("refs/heads/ending-b"));
        QCOMPARE(read.at(1).ref, QStringLiteral("refs/remotes/origin/ending-b"));

        settings.days = 60;
        QCOMPARE(OtherVersionChanges::toLookAt(candidates, QStringLiteral("main"), settings, kNow).size(), 3);
        settings.enabled = false;
        QVERIFY(OtherVersionChanges::toLookAt(candidates, QStringLiteral("main"), settings, kNow).isEmpty());
    }

    void readsGitLog()
    {
        // What `git log -z --name-only --format=%x01%aN%x00%at` prints: newest snapshot first.
        const QByteArray output("\x01" "Ada Lovelace\0" "1793018700\0\nart/Kapak.psd\0.gitease/notes/ada/1.json\0"
                                "\x01" "Çağrı\0" "1793018600\0\nart/Kapak.psd\0Bölüm 2.txt\0",
                                sizeof("\x01" "Ada Lovelace\0" "1793018700\0\nart/Kapak.psd\0.gitease/notes/ada/1.json\0"
                                       "\x01" "Çağrı\0" "1793018600\0\nart/Kapak.psd\0Bölüm 2.txt\0") - 1);
        const QList<OtherVersionChange> changes = OtherVersionChanges::parseLog(output, QStringLiteral("ending-b"));
        QCOMPARE(changes.size(), 2);
        QCOMPARE(changes.at(0).path, QStringLiteral("art/Kapak.psd"));
        QCOMPARE(changes.at(0).person, QStringLiteral("Ada Lovelace")); // the newest change of it
        QCOMPARE(changes.at(0).when, QDateTime::fromSecsSinceEpoch(1793018700));
        QCOMPARE(changes.at(1).path, QStringLiteral("Bölüm 2.txt"));
        QCOMPARE(changes.at(1).person, QStringLiteral("Çağrı"));
        QCOMPARE(changes.at(1).version, QStringLiteral("ending-b"));
        QVERIFY(OtherVersionChanges::parseLog(QByteArray(), QStringLiteral("x")).isEmpty());
    }

    void keepsTheNewestPerFileAndVersion()
    {
        const QList<OtherVersionChange> kept = OtherVersionChanges::merged({
            change(QStringLiteral("b.psd"), QStringLiteral("ending-b"), 5),
            change(QStringLiteral("a.psd"), QStringLiteral("ending-b"), 9),
            change(QStringLiteral("b.psd"), QStringLiteral("ending-b"), 2, true), // the online copy is newer
            change(QStringLiteral("b.psd"), QStringLiteral("ending-c"), 1),
            change(QStringLiteral("a.psd"), QStringLiteral("ending-b"), 9, true), // as new: the online one
        });
        QCOMPARE(kept.size(), 3);
        QCOMPARE(kept.at(0).path, QStringLiteral("a.psd"));
        QVERIFY(kept.at(0).online);
        QCOMPARE(kept.at(1).version, QStringLiteral("ending-c")); // newest first within a file
        QCOMPARE(kept.at(2).version, QStringLiteral("ending-b"));
        QCOMPARE(kept.at(2).when, kNow.addSecs(-2 * 3600));
        QVERIFY(kept.at(2).online);
    }

    void warnsAboutChangedFilesNotDismissed()
    {
        const QList<OtherVersionChange> changes{
            change(QStringLiteral("art/Kapak.psd"), QStringLiteral("ending-b"), 1),
            change(QStringLiteral("art/Eski ad.psd"), QStringLiteral("ending-b"), 1),
            change(QStringLiteral("art/Kapak.psd"), QStringLiteral("ending-c"), 1),
            change(QStringLiteral("untouched.txt"), QStringLiteral("ending-b"), 1),
        };
        const QList<FileChange> files{
            {QStringLiteral("art/Kapak.psd"), QString(), ChangeKind::Modified},
            {QStringLiteral("art/Yeni ad.psd"), QStringLiteral("art/Eski ad.psd"), ChangeKind::Renamed},
        };
        QCOMPARE(OtherVersionChanges::toWarn(changes, files, {}).size(), 3);
        const QSet<QString> dismissed{OtherVersionChanges::dismissKey(QStringLiteral("ending-c"), QStringLiteral("art/Kapak.psd"))};
        const QList<OtherVersionChange> warned = OtherVersionChanges::toWarn(changes, files, dismissed);
        QCOMPARE(warned.size(), 2);
        QCOMPARE(warned.at(0).version, QStringLiteral("ending-b"));
        QCOMPARE(warned.at(1).path, QStringLiteral("art/Eski ad.psd"));
    }

    void remembersDismissed()
    {
        const QSet<QString> keys{OtherVersionChanges::dismissKey(QStringLiteral("son/İkinci"), QStringLiteral("Çizim/ağaç.psd")),
                                 OtherVersionChanges::dismissKey(QStringLiteral("ending-b"), QStringLiteral("a.txt"))};
        QCOMPARE(OtherVersionChanges::readDismissed(OtherVersionChanges::dismissedRecord(keys)), keys);
        QVERIFY(OtherVersionChanges::readDismissed("not json").isEmpty());
        QVERIFY(OtherVersionChanges::readDismissed(QByteArray()).isEmpty());
    }

    void settingsRoundTrip()
    {
        QCOMPARE(ProjectConfig::otherVersions({}), ProjectConfig::OtherVersions{});
        ProjectConfig::OtherVersions chosen;
        chosen.enabled = false;
        chosen.days = 14;
        chosen.skippedVersions = {QStringLiteral("release/*"), QStringLiteral("hotfix/*")};
        const QByteArray json = ProjectConfig::withOtherVersions("{\"mainFile\":\"Oyun.uproject\"}", chosen);
        QCOMPARE(ProjectConfig::otherVersions(json), chosen);
        QCOMPARE(ProjectConfig::mainFile(json), std::optional<QString>(QStringLiteral("Oyun.uproject")));
        // A number out of range is brought back inside it.
        QCOMPARE(ProjectConfig::otherVersions("{\"otherVersions\":{\"days\":0}}").days, 1);
        QCOMPARE(ProjectConfig::otherVersions("{\"otherVersions\":{\"days\":5000}}").days, ProjectConfig::kOtherVersionsMaxDays);
    }

    void saysHowLongAgo()
    {
        QCOMPARE(OtherVersionChanges::howLongAgo(kNow.addSecs(-20), kNow), QStringLiteral("just now"));
        QCOMPARE(OtherVersionChanges::howLongAgo(kNow.addSecs(-5 * 60), kNow), QStringLiteral("5 min ago"));
        QCOMPARE(OtherVersionChanges::howLongAgo(kNow.addSecs(-3 * 3600), kNow), QStringLiteral("3 h ago"));
        QCOMPARE(OtherVersionChanges::howLongAgo(kNow.addDays(-1), kNow), QStringLiteral("1 day ago"));
        QCOMPARE(OtherVersionChanges::describe(change(QStringLiteral("a.psd"), QStringLiteral("ending-b"), 48), kNow),
                 QStringLiteral("Changed in ending-b by Ada, 2 days ago"));
    }

    // ---- A real project ----

    void findsChangesHereAndOnline()
    {
        QTemporaryDir onlineDir;
        QVERIFY(onlineDir.isValid());
        const QString onlineUrl = QDir(onlineDir.path()).filePath(QStringLiteral("çevrimiçi.git"));
        TempRepo me(QStringLiteral("yerel proje"));
        QVERIFY(me.isValid());
        me.git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), onlineUrl});
        me.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), onlineUrl});
        me.writeFile(QStringLiteral("art/Kapak.psd"), "one");
        me.writeFile(QStringLiteral("notlar.txt"), "one");
        me.writeFile(QStringLiteral("müzik.wav"), "one");
        me.commitAll(QStringLiteral("First"));
        const QString main = QString::fromUtf8(me.git({QStringLiteral("branch"), QStringLiteral("--show-current")})).trimmed();

        // A version on this computer, changed by Ada.
        me.git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("ending-b")});
        me.writeFile(QStringLiteral("art/Kapak.psd"), "Ada's");
        me.writeFile(QStringLiteral("Bölüm 2.txt"), "new");
        me.git({QStringLiteral("add"), QStringLiteral("-A")});
        me.git({QStringLiteral("-c"), QStringLiteral("user.name=Ada Lovelace"), QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("Ada's")});
        // A version only online: uploaded, then this computer's copy deleted.
        me.git({QStringLiteral("checkout"), QStringLiteral("-q"), main});
        me.git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("ending-c")});
        me.writeFile(QStringLiteral("müzik.wav"), "Grace's");
        me.git({QStringLiteral("add"), QStringLiteral("-A")});
        me.git({QStringLiteral("-c"), QStringLiteral("user.name=Grace"), QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("Grace's")});
        me.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("ending-c")});
        me.git({QStringLiteral("checkout"), QStringLiteral("-q"), main});
        me.git({QStringLiteral("branch"), QStringLiteral("-q"), QStringLiteral("-D"), QStringLiteral("ending-c")});
        // The current version moves on too: its own changes never count.
        me.writeFile(QStringLiteral("notlar.txt"), "two");
        me.commitAll(QStringLiteral("Mine"));

        // Opening makes the versions this person's own copies, so the snapshot is named by its id.
        const QString adas = QString::fromUtf8(me.git({QStringLiteral("rev-parse"), QStringLiteral("ending-b")})).trimmed();
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(me.root()));
        runOk(service.findOtherVersionChanges());
        const QList<OtherVersionChange> found = service.state()->otherVersionChanges();
        QCOMPARE(found.size(), 3);
        QCOMPARE(found.at(0).path, QStringLiteral("Bölüm 2.txt"));
        QCOMPARE(found.at(1).path, QStringLiteral("art/Kapak.psd"));
        QCOMPARE(found.at(1).version, QStringLiteral("ending-b"));
        QCOMPARE(found.at(1).person, QStringLiteral("Ada Lovelace"));
        QVERIFY(!found.at(1).online);
        QCOMPARE(found.at(2).path, QStringLiteral("müzik.wav"));
        QCOMPARE(found.at(2).version, QStringLiteral("ending-c"));
        QCOMPARE(found.at(2).person, QStringLiteral("Grace"));
        QVERIFY(found.at(2).online);
        QVERIFY(found.at(1).colorIndex != found.at(2).colorIndex);

        // Changing one of them here makes it a warning.
        me.writeFile(QStringLiteral("art/Kapak.psd"), "mine");
        runOk(service.refreshStatus());
        const QList<OtherVersionChange> warned = OtherVersionChanges::toWarn(service.state()->otherVersionChanges(),
                                                                             service.state()->status().files, {});
        QCOMPARE(warned.size(), 1);
        QCOMPARE(warned.at(0).version, QStringLiteral("ending-b"));

        // Bringing the version in leaves nothing of it to warn about.
        me.git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--"), QStringLiteral("art/Kapak.psd")});
        me.git({QStringLiteral("merge"), QStringLiteral("-q"), QStringLiteral("--no-edit"), adas});
        runOk(service.refreshStatus());
        runOk(service.findOtherVersionChanges());
        QCOMPARE(service.state()->otherVersionChanges().size(), 1);
        QCOMPARE(service.state()->otherVersionChanges().at(0).version, QStringLiteral("ending-c"));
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

QTEST_GUILESS_MAIN(TestOtherVersionChanges)
#include "tst_otherversionchanges.moc"
