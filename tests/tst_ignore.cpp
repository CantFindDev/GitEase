#include "core/lfs/IgnoreList.h"
#include "core/lfs/IgnoreTemplates.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

/// The `.gitignore` lines of `choices`, in order.
QStringList linesOf(const QList<IgnoreChoice> &choices)
{
    QStringList lines;
    for (const IgnoreChoice &choice : choices)
        lines.append(choice.line);
    return lines;
}

} // namespace

class TestIgnore : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        m_platform = platform::createPlatform();
    }

    void init() { m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()}); }
    void cleanup() { m_service.reset(); }

    void offersFourChoicesForADeepFile()
    {
        const QList<IgnoreChoice> choices = IgnoreList::choicesFor(QStringLiteral("Assets/Art/temp.psd"), false);
        QCOMPARE(linesOf(choices), (QStringList{QStringLiteral("/Assets/Art/temp.psd"), QStringLiteral("*.psd"),
                                                QStringLiteral("/Assets/Art/"), QStringLiteral("/Assets/")}));
        QCOMPARE(choices.at(1).label, QStringLiteral(".psd"));
        QCOMPARE(choices.at(2).label, QStringLiteral("Art"));
    }

    void leavesOutChoicesThatWouldRepeat()
    {
        QCOMPARE(linesOf(IgnoreList::choicesFor(QStringLiteral("Assets/temp.psd"), false)),
                 (QStringList{QStringLiteral("/Assets/temp.psd"), QStringLiteral("*.psd"), QStringLiteral("/Assets/")}));
        QCOMPARE(linesOf(IgnoreList::choicesFor(QStringLiteral("README"), false)),
                 QStringList{QStringLiteral("/README")});
        QCOMPARE(linesOf(IgnoreList::choicesFor(QStringLiteral(".env"), false)), QStringList{QStringLiteral("/.env")});
        QCOMPARE(linesOf(IgnoreList::choicesFor(QStringLiteral("Assets/Art"), true)),
                 (QStringList{QStringLiteral("/Assets/Art/"), QStringLiteral("/Assets/")}));
        QCOMPARE(linesOf(IgnoreList::choicesFor(QStringLiteral("Build/"), true)), QStringList{QStringLiteral("/Build/")});
    }

    void escapesWildcardsAndTrailingSpaces()
    {
        QCOMPARE(IgnoreList::choicesFor(QStringLiteral("a[1]/b*c?.txt"), false).constFirst().line,
                 QStringLiteral("/a\\[1]/b\\*c\\?.txt"));
        QCOMPARE(IgnoreList::escaped(QStringLiteral("name ")), QStringLiteral("name\\ "));
        QCOMPARE(IgnoreList::choicesFor(QStringLiteral("Şarkılar/ses kaydı.wav"), false).constFirst().line,
                 QStringLiteral("/Şarkılar/ses kaydı.wav"));
    }

    void startsTheSectionInAnEmptyFile()
    {
        QCOMPARE(IgnoreList::updated({}, {QStringLiteral("*.psd")}), QByteArray("# Added by GitEase\n*.psd\n"));
    }

    void keepsOtherLinesAndSortsItsOwn()
    {
        const QByteArray before("# mine\nnode_modules/\n\n# Added by GitEase\n/b/\n\n# later\n*.log\n");
        const QByteArray after = IgnoreList::updated(before, {QStringLiteral("/a/")});
        QCOMPARE(after, QByteArray("# mine\nnode_modules/\n\n# Added by GitEase\n/a/\n/b/\n\n# later\n*.log\n"));
        QCOMPARE(IgnoreList::addedByGitEase(after), (QStringList{QStringLiteral("/a/"), QStringLiteral("/b/")}));
    }

    void addingTwiceChangesNothing()
    {
        const QByteArray once = IgnoreList::updated("build/\n", {QStringLiteral("*.tmp")});
        QCOMPARE(once, QByteArray("build/\n\n# Added by GitEase\n*.tmp\n"));
        QCOMPARE(IgnoreList::updated(once, {QStringLiteral("*.tmp")}), once);
        QCOMPARE(IgnoreList::updated(once, {QStringLiteral("build/")}), once);
    }

    void keepsWindowsLineEndings()
    {
        QCOMPARE(IgnoreList::updated("a\r\n", {QStringLiteral("/b")}), QByteArray("a\r\n\r\n# Added by GitEase\r\n/b\r\n"));
    }

    void removingTheLastLineRemovesTheSection()
    {
        const QByteArray before("build/\n\n# Added by GitEase\n*.tmp\n");
        QCOMPARE(IgnoreList::updated(before, {}, {QStringLiteral("*.tmp")}), QByteArray("build/\n"));
    }

    void keepsExceptionsAfterTheRulesTheyAnswer()
    {
        const QByteArray text = IgnoreList::updated({}, {QStringLiteral("*.psd"), QStringLiteral("!/Art/hero.psd"), QStringLiteral("/build/")});
        QCOMPARE(text, QByteArray("# Added by GitEase\n*.psd\n/build/\n!/Art/hero.psd\n"));
    }

    void writesAnExceptionForOnePath()
    {
        QCOMPARE(IgnoreList::exceptionFor(QStringLiteral("Art/hero [final].psd"), false), QStringLiteral("!/Art/hero \\[final].psd"));
        QCOMPARE(IgnoreList::exceptionFor(QStringLiteral("build/"), true), QStringLiteral("!/build/"));
    }

    void removesOnlyTheLineThatStillReadsTheSame()
    {
        const QByteArray text("# mine\nbuild/\n*.log\n");
        QCOMPARE(IgnoreList::withoutLine(text, 3, QStringLiteral("*.log")), QByteArray("# mine\nbuild/\n"));
        QCOMPARE(IgnoreList::withoutLine(text, 3, QStringLiteral("*.tmp")), text);
        QCOMPARE(IgnoreList::withoutLine(text, 9, QStringLiteral("*.log")), text);
        const QByteArray ours("build/\n\n# Added by GitEase\n*.tmp\n");
        QCOMPARE(IgnoreList::withoutLine(ours, 4, QStringLiteral("*.tmp")), QByteArray("build/\n"));
    }

    void listsRulesWithTheirLines()
    {
        const QList<IgnoreRule> rules = IgnoreList::rulesOf("# hand\nbuild/\n\n# Added by GitEase\n*.tmp\n!/keep.tmp\n");
        QCOMPARE(rules.size(), 3);
        QCOMPARE(rules.at(0).line, 2);
        QVERIFY(!rules.at(0).byGitEase);
        QCOMPARE(rules.at(1).pattern, QStringLiteral("*.tmp"));
        QVERIFY(rules.at(1).byGitEase);
        QVERIFY(rules.at(2).exception);
    }

    void readsCheckIgnoreRecords()
    {
        const char raw[] = ".gitignore\0" "2\0" "*.log\0" "a b.log\0" "sub/.gitignore\0" "1\0" "out/\0" "sub/out/\0";
        const QByteArray output(raw, sizeof(raw) - 1);
        const QList<LeftOutMatch> matches = IgnoreList::parseCheckIgnore(output);
        QCOMPARE(matches.size(), 2);
        QCOMPARE(matches.at(0).path, QStringLiteral("a b.log"));
        QCOMPARE(matches.at(0).line, 2);
        QCOMPARE(matches.at(1).listPath, QStringLiteral("sub/.gitignore"));
        QVERIFY(IgnoreList::isProjectList(QStringLiteral("sub/.gitignore")));
        QVERIFY(!IgnoreList::isProjectList(QStringLiteral(".git/info/exclude")));
        QVERIFY(!IgnoreList::isProjectList(QStringLiteral("/Users/me/.config/git/ignore")));
    }

    void recognisesKindsOfProject()
    {
        QCOMPARE(IgnoreTemplates::detect({QStringLiteral("Assets"), QStringLiteral("ProjectSettings"), QStringLiteral("Packages")}, {}),
                 QStringList{QStringLiteral("unity")});
        QCOMPARE(IgnoreTemplates::detect({QStringLiteral("Content")}, {QStringLiteral("Oyun.uproject")}), QStringList{QStringLiteral("unreal")});
        QCOMPARE(IgnoreTemplates::detect({QStringLiteral("Assets"), QStringLiteral("ProjectSettings")}, {QStringLiteral("Ses.fspro")}),
                 (QStringList{QStringLiteral("unity"), QStringLiteral("fmod")}));
        QVERIFY(IgnoreTemplates::find(QStringLiteral("fmod"))->lines.contains(QStringLiteral(".unsaved/")));
        QCOMPARE(IgnoreTemplates::detect({}, {QStringLiteral("project.godot"), QStringLiteral("requirements.txt")}),
                 (QStringList{QStringLiteral("godot"), QStringLiteral("python")}));
        QVERIFY(IgnoreTemplates::detect({QStringLiteral("Assets")}, {QStringLiteral("cover.psd")}).isEmpty());
    }

    void suggestsOnlyWhatIsMissingAndNotDeclined()
    {
        const QStringList unity{QStringLiteral("unity")};
        QCOMPARE(IgnoreTemplates::suggestion(unity, {}, {}), QStringLiteral("unity"));
        QVERIFY(IgnoreTemplates::suggestion(unity, {}, unity).isEmpty());
        const IgnoreTemplate *full = IgnoreTemplates::find(QStringLiteral("unity"));
        QVERIFY(full);
        const QByteArray covered = IgnoreList::updated({}, full->lines);
        QVERIFY(IgnoreTemplates::suggestion(unity, covered, {}).isEmpty());
        QVERIFY(IgnoreTemplates::missingLines(*full, covered).isEmpty());
        QByteArray clutterMissing = covered;
        clutterMissing.replace("Thumbs.db\n", "");
        QVERIFY(IgnoreTemplates::suggestion(unity, clutterMissing, {}).isEmpty());
    }

    void remembersNoThanksPerComputer()
    {
        QTemporaryDir dir;
        QVERIFY(IgnoreTemplates::declined(dir.path()).isEmpty());
        QVERIFY(IgnoreTemplates::decline(dir.path(), QStringLiteral("unity")));
        QVERIFY(IgnoreTemplates::decline(dir.path(), QStringLiteral("unity")));
        QCOMPARE(IgnoreTemplates::declined(dir.path()), QStringList{QStringLiteral("unity")});
    }

    void appliesATemplateAsOneSnapshot()
    {
        TempRepo repo(QStringLiteral("oyun projesi"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("Assets/Player.cs"), "class Player {}\n");
        repo.writeFile(QStringLiteral("ProjectSettings/ProjectVersion.txt"), "6000\n");
        repo.writeFile(QStringLiteral(".gitignore"), "# mine\n*.tmp\n.DS_Store\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("Library/cache.bin"), "x");
        open(repo.root());

        run(m_service->applyIgnoreTemplate(QStringLiteral("unity")));
        const QByteArray list = repo.readFile(QStringLiteral(".gitignore"));
        QVERIFY(list.startsWith("# mine\n*.tmp\n.DS_Store\n"));
        QVERIFY(list.contains("/[Ll]ibrary/\n"));
        QCOMPARE(list.count(".DS_Store"), 1);
        QVERIFY(m_service->state()->status().files.isEmpty());
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("Leave out Unity files"));
    }

    void takesAGiteaseLineBackOutAndLeavesOthers()
    {
        TempRepo repo(QStringLiteral("geri al"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral(".gitignore"), "build/\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("cache.tmp"), "x");
        open(repo.root());
        run(m_service->ignorePath(QStringLiteral("*.tmp"), false));
        QVERIFY(m_service->state()->status().files.isEmpty());

        run(m_service->stopLeavingOut({QStringLiteral("*.tmp"), QStringLiteral("build/")}));
        QCOMPARE(repo.readFile(QStringLiteral(".gitignore")), QByteArray("build/\n"));
        QCOMPARE(m_service->state()->status().files.size(), 1);
        // Undoing the only change of a snapshot on this computer alone takes that snapshot off.
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("First"));
        QVERIFY(!repo.git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-fold/")}).trimmed().isEmpty());
    }

    void leavingOutGoesIntoTheLatestSnapshotWhileItIsOnThisComputerOnly()
    {
        TempRepo repo(QStringLiteral("katla"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("story.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("story.txt"), "two\n");
        repo.commitAll(QStringLiteral("Second chapter"));
        open(repo.root());
        const QByteArray second = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed();
        const QByteArray date = repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%ad")});

        run(m_service->ignorePath(QStringLiteral("*.tmp"), false));
        run(m_service->ignorePath(QStringLiteral("*.log"), false));

        QCOMPARE(repo.git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(), QByteArray("2"));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("Second chapter"));
        QCOMPARE(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%ad")}), date);
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:story.txt")}), QByteArray("two\n"));
        const QByteArray list = repo.git({QStringLiteral("show"), QStringLiteral("HEAD:.gitignore")});
        QVERIFY(list.contains("*.tmp") && list.contains("*.log"));
        QVERIFY(m_service->state()->status().files.isEmpty());
        QVERIFY(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-fold/")})
                    .contains(second));
    }

    void leavingOutMakesItsOwnSnapshotWhenTheLatestIsOnline()
    {
        TempRepo repo(QStringLiteral("çevrimiçi"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("story.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("story.txt"), "two\n");
        repo.commitAll(QStringLiteral("Second chapter"));
        repo.git({QStringLiteral("update-ref"), QStringLiteral("refs/remotes/origin/main"), QStringLiteral("HEAD")});
        open(repo.root());

        run(m_service->ignorePath(QStringLiteral("*.tmp"), false));

        QCOMPARE(repo.git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(), QByteArray("3"));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}), repo.git({QStringLiteral("rev-parse"), QStringLiteral("origin/main")}));
    }

    void leavesANewFileOutAndSavesTheList()
    {
        TempRepo repo(QStringLiteral("dışarıda bırak"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("Render Out/frame 1.png"), "png");
        repo.writeFile(QStringLiteral("draft.txt"), "draft");
        open(repo.root());

        auto preview = std::make_shared<IgnorePreview>();
        run(m_service->previewIgnore(QStringLiteral("/Render Out/"), [preview](const IgnorePreview &found) { *preview = found; }));
        QCOMPARE(preview->newFiles, 1);
        QVERIFY(preview->saved.isEmpty());

        run(m_service->ignorePath(QStringLiteral("/Render Out/"), false));
        QCOMPARE(repo.readFile(QStringLiteral(".gitignore")), QByteArray("# Added by GitEase\n/Render Out/\n"));
        QVERIFY(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--name-only"), QStringLiteral("--format=")})
                    .trimmed() == ".gitignore");
        QVERIFY(repo.exists(QStringLiteral("Render Out/frame 1.png")));
        const QList<FileChange> files = m_service->state()->status().files;
        QCOMPARE(files.size(), 1);
        QCOMPARE(files.constFirst().path, QStringLiteral("draft.txt"));

        const QByteArray head = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        run(m_service->ignorePath(QStringLiteral("/Render Out/"), false));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
    }

    void stopsKeepingASavedFileButLeavesItOnDiskAndOtherWorkStaged()
    {
        TempRepo repo(QStringLiteral("artık tutma"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("secret.env"), "key\n");
        repo.writeFile(QStringLiteral("story.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("story.txt"), "two\n");
        repo.git({QStringLiteral("add"), QStringLiteral("story.txt")});
        open(repo.root());

        auto preview = std::make_shared<IgnorePreview>();
        run(m_service->previewIgnore(QStringLiteral("/secret.env"), [preview](const IgnorePreview &found) { *preview = found; }));
        QCOMPARE(preview->saved, QStringList{QStringLiteral("secret.env")});

        run(m_service->ignorePath(QStringLiteral("/secret.env"), true));
        QVERIFY(repo.exists(QStringLiteral("secret.env")));
        QCOMPARE(repo.git({QStringLiteral("ls-tree"), QStringLiteral("--name-only"), QStringLiteral("HEAD")}),
                 QByteArray(".gitignore\nstory.txt\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:story.txt")}), QByteArray("one\n"));
        QCOMPARE(repo.git({QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only")}),
                 QByteArray("story.txt\n"));
        QCOMPARE(repo.git({QStringLiteral("ls-files"), QStringLiteral("secret.env")}), QByteArray());
    }

    void leavingOutBeforeTheFirstSnapshotMakesIt()
    {
        TempRepo repo(QStringLiteral("ilk"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("cache.tmp"), "x");
        open(repo.root());
        run(m_service->ignorePath(QStringLiteral("*.tmp"), false));
        QCOMPARE(repo.git({QStringLiteral("ls-tree"), QStringLiteral("--name-only"), QStringLiteral("HEAD")}),
                 QByteArray(".gitignore\n"));
        QVERIFY(m_service->state()->status().files.isEmpty());
    }

    void listsWhatIsLeftOutWithItsRule()
    {
        TempRepo repo(QStringLiteral("görünmeyen"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral(".gitignore"), "build/\n*.log\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("build/out 1.bin"), "x");
        repo.writeFile(QStringLiteral("build/out 2.bin"), "x");
        repo.writeFile(QStringLiteral("Logs/run one.log"), "x");
        open(repo.root());

        auto found = std::make_shared<QList<LeftOutMatch>>();
        run(m_service->loadLeftOut([found](const QList<LeftOutMatch> &matches) { *found = matches; }));
        QCOMPARE(found->size(), 2);
        QCOMPARE(found->at(0).path, QStringLiteral("Logs/run one.log"));
        QCOMPARE(found->at(0).line, 2);
        QCOMPARE(found->at(1).path, QStringLiteral("build/"));
        QCOMPARE(found->at(1).pattern, QStringLiteral("build/"));
    }

    void bringsBackOneFileAndKeepsTheRule()
    {
        TempRepo repo(QStringLiteral("geri getir"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral(".gitignore"), "*.psd\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("Art/hero.psd"), "x");
        repo.writeFile(QStringLiteral("Art/sketch.psd"), "x");
        open(repo.root());
        QVERIFY(m_service->state()->status().files.isEmpty());

        run(m_service->stopLeavingOutPath(QStringLiteral("Art/hero.psd"), false));
        QCOMPARE(repo.readFile(QStringLiteral(".gitignore")), QByteArray("*.psd\n\n# Added by GitEase\n!/Art/hero.psd\n"));
        const QList<FileChange> files = m_service->state()->status().files;
        QCOMPARE(files.size(), 1);
        QCOMPARE(files.constFirst().path, QStringLiteral("Art/hero.psd"));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("Stop leaving out Art/hero.psd"));
    }

    void refusesAnExceptionALaterRuleWouldUndo()
    {
        TempRepo repo(QStringLiteral("sonraki kural"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral(".gitignore"), "# Added by GitEase\n/x/\n\n*.psd\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("hero.psd"), "x");
        open(repo.root());
        const QByteArray before = repo.readFile(QStringLiteral(".gitignore"));
        const QByteArray head = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const auto outcome = track(m_service->stopLeavingOutPath(QStringLiteral("hero.psd"), false));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QCOMPARE(outcome->state, GitOperation::State::Failed);
        QCOMPARE(outcome->error.id, QStringLiteral("guard_stillLeftOut"));
        QCOMPARE(repo.readFile(QStringLiteral(".gitignore")), before);
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
    }

    void removesAHandWrittenRuleAndSavesIt()
    {
        TempRepo repo(QStringLiteral("kuralı kaldır"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral(".gitignore"), "# mine\nbuild/\n*.log\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("run.log"), "x");
        open(repo.root());

        run(m_service->removeLeaveOutRule(QStringLiteral(".gitignore"), 3, QStringLiteral("*.log")));
        QCOMPARE(repo.readFile(QStringLiteral(".gitignore")), QByteArray("# mine\nbuild/\n"));
        QCOMPARE(m_service->state()->status().files.size(), 1);
        QCOMPARE(repo.git({QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral(".gitignore")}), QByteArray());

        const auto stale = track(m_service->removeLeaveOutRule(QStringLiteral(".gitignore"), 3, QStringLiteral("*.log")));
        QTRY_VERIFY_WITH_TIMEOUT(stale->finished, 60000);
        QCOMPARE(stale->error.id, QStringLiteral("guard_leftOutListChanged"));
    }

    void savesTheListWrittenAsText()
    {
        TempRepo repo(QStringLiteral("metin"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "x");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());
        run(m_service->saveLeaveOutList("*.tmp\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:.gitignore")}), QByteArray("*.tmp\n"));
    }

private:
    void open(const QString &root)
    {
        const auto outcome = track(m_service->openRepository(root));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (outcome->state != GitOperation::State::Succeeded)
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
    }

    void run(GitOperation *operation)
    {
        const auto outcome = track(operation);
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000); }();
        if (outcome->state != GitOperation::State::Succeeded) {
            QTest::qFail(qPrintable(outcome->error.title() + QStringLiteral(" / ") + outcome->error.details),
                         __FILE__, __LINE__);
        }
    }

    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestIgnore)
#include "tst_ignore.moc"
