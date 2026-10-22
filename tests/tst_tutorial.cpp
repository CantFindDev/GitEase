#include "core/i18n/Localization.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "core/tutorial/PracticeProject.h"
#include "core/tutorial/Tour.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;
using namespace gitease;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

/// A project on "main" at snapshot `head` with `changed` changed files.
TourFacts factsAt(const QString &head, int changed = 0)
{
    TourFacts facts;
    facts.headCommit = head;
    facts.versionName = QStringLiteral("main");
    facts.changedFiles = changed;
    return facts;
}

/// Runs git in `folder` and gives back what it wrote, trimmed.
QString gitIn(const QString &folder, const QStringList &arguments)
{
    QProcess git;
    git.setWorkingDirectory(folder);
    git.start(TempRepo::gitPath(), arguments);
    git.waitForFinished(30000);
    return QString::fromUtf8(git.readAllStandardOutput()).trimmed();
}

} // namespace

class TestTutorial : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    // ---- The steps ----

    void theShippedTourReadsAndEveryStepHasWords()
    {
        const Tour tour = Tour::shipped();
        QVERIFY(tour.steps().size() > 20);
        QCOMPARE(tour.chapters(), (QStringList{QStringLiteral("basics"), QStringLiteral("versions"), QStringLiteral("together"),
                                               QStringLiteral("more"), QStringLiteral("advanced")}));
        Localization &words = Localization::instance();
        for (const TourStep &step : tour.steps()) {
            QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.title").arg(step.id)), qPrintable(step.id));
            QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.body").arg(step.id)), qPrintable(step.id));
        }
        for (const QString &chapter : tour.chapters())
            QVERIFY2(words.has(QStringLiteral("tutorial.chapters.") + chapter), qPrintable(chapter));
    }

    void aBrokenTourIsRefused()
    {
        QVERIFY(!Tour::fromJson("not json"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","done":"flying"}]}]})"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","action":"dance"}]}]})"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"steps":[{"id":"x"}]}]})"));
        QVERIFY(Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","done":"saved"}]}]})"));
    }

    void chaptersAreSkippedWhole()
    {
        const std::optional<Tour> tour = Tour::fromJson(R"({"chapters":[
            {"id":"a","steps":[{"id":"a1"},{"id":"a2"},{"id":"a3"}]},
            {"id":"b","steps":[{"id":"b1"},{"id":"b2"}]}]})");
        QVERIFY(tour);
        QCOMPARE(tour->nextChapter(1), 3);
        QCOMPARE(tour->nextChapter(3), 5);
        QCOMPARE(tour->chapterStart(QStringLiteral("b")), 3);
        QCOMPARE(tour->placeInChapter(1), std::make_pair(2, 3));
        QCOMPARE(tour->placeInChapter(4), std::make_pair(2, 2));
    }

    void aStepThatOnlyFitsSometimesIsPassedBy()
    {
        const std::optional<Tour> tour = Tour::fromJson(R"({"chapters":[{"id":"a","steps":[
            {"id":"sync"},{"id":"decide","onlyIf":"deciding"},{"id":"done"}]}]})");
        QVERIFY(tour);
        TourFacts calm = factsAt(QStringLiteral("tip"));
        QCOMPARE(tour->nextShown(0, calm), 2);
        QCOMPARE(tour->previousShown(2, calm), 0);
        TourFacts deciding = calm;
        deciding.deciding = true;
        QCOMPARE(tour->nextShown(0, deciding), 1);
        QCOMPARE(tour->nextShown(2, deciding), 3);
    }

    void stepsAreDoneByWhatChanged()
    {
        const TourFacts start = factsAt(QStringLiteral("one"));
        QVERIFY(!Tour::holds(TourCondition::Manual, start, start, 0));
        QVERIFY(!Tour::holds(TourCondition::Saved, start, start, 0));
        QVERIFY(Tour::holds(TourCondition::Saved, start, factsAt(QStringLiteral("two")), 0));

        TourFacts visiting = factsAt(QStringLiteral("old"));
        visiting.visiting = true;
        visiting.versionName.clear();
        QVERIFY(!Tour::holds(TourCondition::Saved, start, visiting, 0)); // going back isn't saving
        QVERIFY(Tour::holds(TourCondition::Visiting, start, visiting, 0));
        QVERIFY(!Tour::holds(TourCondition::Returned, visiting, visiting, 0));
        QVERIFY(Tour::holds(TourCondition::Returned, visiting, start, 0));

        // Thrown away: only once something had changed during the step.
        QVERIFY(!Tour::holds(TourCondition::FilesCleared, start, start, 0));
        QVERIFY(Tour::holds(TourCondition::FilesCleared, start, start, 2));
        QVERIFY(Tour::holds(TourCondition::FilesChanged, start, factsAt(QStringLiteral("one"), 1), 0));

        TourFacts mine = start;
        mine.versionName = QStringLiteral("my-ideas");
        QVERIFY(Tour::holds(TourCondition::VersionChanged, start, mine, 0));
        QVERIFY(!Tour::holds(TourCondition::OnMain, start, mine, 0));
        QVERIFY(Tour::holds(TourCondition::OnMain, mine, start, 0));
    }

    void syncingIsDoneWhenUploadedOrWaitingForChoices()
    {
        TourFacts start = factsAt(QStringLiteral("mine"));
        start.aheadCount = 1;
        QVERIFY(!Tour::holds(TourCondition::DecidedOrSynced, start, start, 0));
        TourFacts uploaded = factsAt(QStringLiteral("mine-on-top"));
        QVERIFY(Tour::holds(TourCondition::DecidedOrSynced, start, uploaded, 0));
        TourFacts deciding = start;
        deciding.deciding = true;
        QVERIFY(Tour::holds(TourCondition::DecidedOrSynced, start, deciding, 0));
        QVERIFY(!Tour::holds(TourCondition::Decided, deciding, deciding, 0));
        QVERIFY(Tour::holds(TourCondition::Decided, deciding, uploaded, 0));
    }

    // ---- The practice project ----

    void theShippedPracticeProjectReads()
    {
        const std::optional<PracticeProject> project = PracticeProject::shipped(QStringLiteral("xx"));
        QVERIFY(project);
        QVERIFY(project->history.size() >= 5);
        QCOMPARE(project->teammateTitle.path, QStringLiteral("title.txt"));
        QVERIFY(project->forMe.contains(QStringLiteral("title.txt")));
        QVERIFY(!project->forMe.value(QStringLiteral("title.txt")).adds); // replaces the line the teammate changes
        // Every file a step offers to change is in the project.
        const Tour tour = Tour::shipped();
        for (const TourStep &step : tour.steps()) {
            if (!step.changeFile.isEmpty())
                QVERIFY2(project->forMe.contains(step.changeFile), qPrintable(step.changeFile));
        }
        QVERIFY(!PracticeProject::fromJson(R"({"history":[]})"));
    }

    void aLineIsAddedOnALineOfItsOwn()
    {
        QCOMPARE(PracticeProject::withLineAdded("a\n", "b"), QByteArray("a\nb\n"));
        QCOMPARE(PracticeProject::withLineAdded("a", "b"), QByteArray("a\nb\n"));
        QCOMPARE(PracticeProject::withLineAdded("", "b"), QByteArray("b\n"));
    }

    void thePracticeProjectIsMadeOnlineAndDownloaded()
    {
        const std::optional<PracticeProject> project = PracticeProject::shipped(QStringLiteral("en"));
        QVERIFY(project);
        QTemporaryDir place;
        const QString folder = QDir(place.path()).filePath(QStringLiteral("alıştırma projesi"));
        const QString online = QDir(place.path()).filePath(QStringLiteral("data/çevrimiçi.git"));
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.makePracticeProject(*project, folder, online));

        QVERIFY(PracticeProject::isPractice(folder));
        QCOMPARE(gitIn(folder, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("origin/main")}).toInt(),
                 int(project->history.size()) - 1); // one snapshot is on ending-ideas
        QCOMPARE(gitIn(folder, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("origin/ending-ideas")}), QStringLiteral("5"));
        QCOMPARE(gitIn(folder, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an")}), QStringLiteral("Lin Park"));
        QFile title(QDir(folder).filePath(QStringLiteral("title.txt")));
        QVERIFY(title.open(QIODevice::ReadOnly));
        QCOMPARE(title.readAll(), QByteArray("The Lighthouse Keeper's Cat"));

        // Again into a used folder: refused. Again elsewhere: the online copy GitEase made is replaced.
        const auto refused = track(service.makePracticeProject(*project, folder, online));
        QTRY_VERIFY(refused->finished);
        QVERIFY(!refused->succeeded());
        runOk(service.makePracticeProject(*project, QDir(place.path()).filePath(QStringLiteral("again")), online));

        // Never a folder GitEase didn't make.
        const QString someoneElses = QDir(place.path()).filePath(QStringLiteral("someone else's"));
        QVERIFY(QDir().mkpath(someoneElses));
        const auto kept = track(service.makePracticeProject(*project, QDir(place.path()).filePath(QStringLiteral("third")), someoneElses));
        QTRY_VERIFY(kept->finished);
        QVERIFY(!kept->succeeded());
        QVERIFY(QFileInfo::exists(someoneElses));
    }

    void theTeammatesChangeArrivesOnSyncAndTheTitleClashes()
    {
        const std::optional<PracticeProject> project = PracticeProject::shipped(QStringLiteral("en"));
        QVERIFY(project);
        QTemporaryDir place;
        const QString folder = QDir(place.path()).filePath(QStringLiteral("practice"));
        const QString online = QDir(place.path()).filePath(QStringLiteral("online.git"));
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(service.makePracticeProject(*project, folder, online));
        gitIn(folder, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Learner")});
        gitIn(folder, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("learner@example.com")});
        runOk(service.openRepository(folder));

        runOk(service.saveAsPracticeTeammate(*project, project->teammateStory, online));
        const QString before = service.state()->status().headCommit;
        runOk(service.sync());
        QVERIFY(service.state()->status().headCommit != before);

        runOk(service.saveAsPracticeTeammate(*project, project->teammateTitle, online));
        runOk(service.changePracticeFile(project->forMe.value(QStringLiteral("title.txt"))));
        QCOMPARE(service.state()->status().shownFiles().size(), 1);
        runOk(service.saveSnapshot(QStringLiteral("My title"), service.state()->status().shownFiles()));
        runOk(service.sync());
        QVERIFY(service.state()->status().replaying || service.state()->status().merging);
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

QTEST_GUILESS_MAIN(TestTutorial)
#include "tst_tutorial.moc"
