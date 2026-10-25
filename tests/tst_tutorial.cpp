#include "core/i18n/Localization.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "core/preview/MidiFile.h"
#include "core/preview/ShaderGraph.h"
#include "core/preview/UnityMaterial.h"
#include "core/tutorial/PracticeProject.h"
#include "core/tutorial/SampleProjects.h"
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
        QVERIFY(tour.steps().size() > 25);
        QCOMPARE(tour.chapters(), (QStringList{QStringLiteral("tour"), QStringLiteral("saving"), QStringLiteral("versions"),
                                               QStringLiteral("aside"), QStringLiteral("time"), QStringLiteral("together"),
                                               QStringLiteral("finish")}));
        // It starts in the practice project, after the introduction: never over the introduction itself.
        QCOMPARE(tour.steps().at(0).id, QStringLiteral("practice"));
        Localization &words = Localization::instance();
        QSet<QString> ids;
        static const QStringList faces{QStringLiteral("calm"), QStringLiteral("happy"), QStringLiteral("joy"), QStringLiteral("party"),
                                       QStringLiteral("wink"), QStringLiteral("sparkle"), QStringLiteral("love"),
                                       QStringLiteral("surprised"), QStringLiteral("worried")};
        for (const TourStep &step : tour.steps()) {
            QVERIFY2(!ids.contains(step.id), qPrintable(step.id)); // an id names one picture and one set of words
            ids.insert(step.id);
            QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.title").arg(step.id)), qPrintable(step.id));
            QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.body").arg(step.id)), qPrintable(step.id));
            if (step.hintIf)
                QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.hint").arg(step.id)), qPrintable(step.id));
            QVERIFY2(faces.contains(step.face), qPrintable(step.id)); // never sad: the picture until its own exists
            // A step that looks for something says what.
            const bool named = step.done == TourCondition::SectionShown || step.done == TourCondition::FileShown
                               || step.done == TourCondition::AnchorShown || step.done == TourCondition::Filled;
            QVERIFY2(!named || !step.value.isEmpty(), qPrintable(step.id));
            // A step that asks for words names them, and the field it reads them from.
            if (step.typed) {
                QVERIFY2(words.has(QStringLiteral("tutorial.step.%1.type").arg(step.id)), qPrintable(step.id));
                QVERIFY2(step.done == TourCondition::Filled && !step.value.isEmpty(), qPrintable(step.id));
            }
            // A step that shows a file in the Content Viewer waits for it to be opened: the viewer floats.
            if (step.anchor.split(QLatin1Char(',')).contains(QStringLiteral("viewer")))
                QVERIFY2(step.done == TourCondition::FileShown, qPrintable(step.id));
        }
        for (const QString &chapter : tour.chapters())
            QVERIFY2(words.has(QStringLiteral("tutorial.chapters.") + chapter), qPrintable(chapter));
    }

    void typedWordsMustBeTheOnesAsked()
    {
        QVERIFY(Tour::typedRight(QStringLiteral("blue-lighthouse"), QStringLiteral("blue-lighthouse")));
        QVERIFY(Tour::typedRight(QStringLiteral("  Make the  lighthouse BLUE "), QStringLiteral("Make the lighthouse blue")));
        QVERIFY(!Tour::typedRight(QStringLiteral("Blue"), QStringLiteral("Make the lighthouse blue")));
        QVERIFY(!Tour::typedRight(QStringLiteral("blue-lighthouse2"), QStringLiteral("blue-lighthouse")));
        QVERIFY(!Tour::typedRight(QString(), QString()));
    }

    void theTutorialWritesSomeWordsItself()
    {
        const std::optional<Tour> tour = Tour::fromJson(R"({"chapters":[{"id":"a","steps":[
            {"id":"write","done":"filled","value":"composer.title","autoType":true},
            {"id":"pick","done":"filled","value":"composer.convention","type":true,"hintIf":"filledOther","lock":"composer.title"},
            {"id":"save","done":"saved"}]}]})");
        QVERIFY(tour);
        const TourStep &write = tour->steps().at(0);
        QVERIFY(write.autoType && write.typed); // the words it writes are still the ones the step waits for
        QCOMPARE(write.locked, QStringList{QStringLiteral("composer.title")}); // nobody types over them
        QCOMPARE(tour->steps().at(1).locked, QStringList{QStringLiteral("composer.title")});
        QVERIFY(tour->steps().at(2).locked.isEmpty()); // given back once a step without the lock comes
        // Writing by itself needs the field to write into.
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","done":"filled","autoType":true}]}]})"));

        // A wrong choice is a hint, never done; the asked one is done.
        TourFacts start = factsAt(QStringLiteral("one"));
        TourFacts now = start;
        now.filledOther = true;
        QVERIFY(Tour::holds(TourCondition::FilledOther, start, now, 0));
        QVERIFY(!Tour::holds(TourCondition::Filled, start, now, 0));
        now.filledOther = false;
        now.filled = true;
        QVERIFY(!Tour::holds(TourCondition::FilledOther, start, now, 0));
        QVERIFY(Tour::holds(TourCondition::Filled, start, now, 0));

        // The shipped tour: the second save's title writes itself, then feat is picked, then Save.
        const Tour shipped = Tour::shipped();
        const int same = shipped.indexOf(QStringLiteral("sameFile"));
        QVERIFY(same >= 0);
        QVERIFY(shipped.steps().at(same).autoType);
        QCOMPARE(shipped.steps().at(same + 1).value, QStringLiteral("composer.convention"));
        QVERIFY(shipped.steps().at(same + 1).locked.contains(QStringLiteral("composer.title")));
        QCOMPARE(Localization::instance().text(QStringLiteral("tutorial.step.sameFileKind.type")), QStringLiteral("feat"));
        QCOMPARE(shipped.steps().at(same + 2).done, TourCondition::Saved);
    }

    void aBrokenTourIsRefused()
    {
        QVERIFY(!Tour::fromJson("not json"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","done":"flying"}]}]})"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","action":"dance"}]}]})"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"steps":[{"id":"x"}]}]})"));
        QVERIFY(!Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","hintIf":"guessing"}]}]})"));
        QVERIFY(Tour::fromJson(R"({"chapters":[{"id":"a","steps":[{"id":"x","done":"saved"}]}]})"));
    }

    void stepsLookForWhatTheyName()
    {
        TourFacts start = factsAt(QStringLiteral("one"));
        TourFacts now = start;
        now.screen = QStringLiteral("files");
        QVERIFY(Tour::holds(TourCondition::SectionShown, start, now, 0, QStringLiteral("files")));
        QVERIFY(!Tour::holds(TourCondition::SectionShown, start, now, 0, QStringLiteral("activity")));
        QVERIFY(!Tour::holds(TourCondition::SectionShown, start, now, 0)); // names nothing: never done

        now.viewerFiles = {QStringLiteral("Assets/Models/Lighthouse.obj")};
        QVERIFY(Tour::holds(TourCondition::FileShown, start, now, 0, QStringLiteral("Assets/Models/Lighthouse.obj")));
        QVERIFY(Tour::holds(TourCondition::FileShown, start, now, 0, QStringLiteral("Models/Lighthouse.obj")));
        QVERIFY(!Tour::holds(TourCondition::FileShown, start, now, 0, QStringLiteral("house.obj"))); // whole names only

        QVERIFY(!Tour::holds(TourCondition::Clicked, start, now, 0));
        now.clicks = 1;
        QVERIFY(Tour::holds(TourCondition::Clicked, start, now, 0));
        now.viewerPinned = !start.viewerPinned;
        QVERIFY(Tour::holds(TourCondition::PinChanged, start, now, 0));
        now.filled = true;
        now.anchorShown = true;
        QVERIFY(Tour::holds(TourCondition::Filled, start, now, 0, QStringLiteral("composer.title")));
        QVERIFY(Tour::holds(TourCondition::AnchorShown, start, now, 0, QStringLiteral("dialog.name")));
        QVERIFY(!Tour::holds(TourCondition::NoteAdded, start, now, 0));
        now.notes = start.notes + 1;
        QVERIFY(Tour::holds(TourCondition::NoteAdded, start, now, 0));
    }

    void goingBackNeedsAnOlderSnapshotAndRewindingOneOfYourOwn()
    {
        TourFacts start = factsAt(QStringLiteral("mine"));
        start.screen = QStringLiteral("history");
        start.aheadCount = 1; // one snapshot of mine, not uploaded yet
        TourFacts newest = start;
        newest.chosenPlace = 0;
        QVERIFY(Tour::holds(TourCondition::LatestChosen, start, newest, 0));
        QVERIFY(!Tour::holds(TourCondition::ChosenOlder, start, newest, 0));
        QVERIFY(Tour::holds(TourCondition::NotRewindable, start, newest, 0));

        TourFacts older = start;
        older.chosenPlace = 1;
        QVERIFY(Tour::holds(TourCondition::ChosenOlder, start, older, 0));
        QVERIFY(Tour::holds(TourCondition::ChosenRewindable, start, older, 0));
        QVERIFY(!Tour::holds(TourCondition::NotRewindable, start, older, 0));

        // Further back, a later snapshot is online already: only "go back", not "rewind".
        TourFacts tooOld = start;
        tooOld.chosenPlace = 3;
        QVERIFY(Tour::holds(TourCondition::ChosenOlder, start, tooOld, 0));
        QVERIFY(!Tour::holds(TourCondition::ChosenRewindable, start, tooOld, 0));
        QVERIFY(Tour::holds(TourCondition::NotRewindable, start, tooOld, 0));

        // Away from History nothing counts as chosen.
        TourFacts elsewhere = older;
        elsewhere.screen = QStringLiteral("changes");
        QVERIFY(!Tour::holds(TourCondition::ChosenOlder, start, elsewhere, 0));
        QVERIFY(!Tour::holds(TourCondition::LatestChosen, start, elsewhere, 0));

        TourFacts rewound = factsAt(QStringLiteral("before-mine"));
        rewound.aheadCount = 0;
        QVERIFY(Tour::holds(TourCondition::Rewound, start, rewound, 0));
        QVERIFY(!Tour::holds(TourCondition::Rewound, start, start, 0));
        TourFacts saved = factsAt(QStringLiteral("mine-again"));
        saved.aheadCount = 2;
        QVERIFY(!Tour::holds(TourCondition::Rewound, start, saved, 0)); // a save isn't a rewind
        // Rewound from a visit: the version now ends at the snapshot visited, not at its newest.
        TourFacts visiting = factsAt(QStringLiteral("before-mine"));
        visiting.visiting = true;
        QVERIFY(Tour::holds(TourCondition::Rewound, visiting, factsAt(QStringLiteral("before-mine")), 0));
        QVERIFY(!Tour::holds(TourCondition::Rewound, visiting, factsAt(QStringLiteral("mine")), 0));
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
        TourFacts saved = factsAt(QStringLiteral("two"));
        saved.aheadCount = 1;
        QVERIFY(Tour::holds(TourCondition::Saved, start, saved, 0));
        // Sync bringing someone's snapshot in moves the newest one, but isn't a save of the person's own.
        QVERIFY(!Tour::holds(TourCondition::Saved, start, factsAt(QStringLiteral("two")), 0));
        QVERIFY(Tour::holds(TourCondition::HeadMoved, start, factsAt(QStringLiteral("two")), 0));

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
        // Every file a step changes by itself is in the project, and every file a step asks to open.
        const Tour tour = Tour::shipped();
        QSet<QString> files;
        for (const PracticeSnapshot &snapshot : project->history) {
            for (auto file = snapshot.files.cbegin(); file != snapshot.files.cend(); ++file)
                files.insert(file.key());
        }
        for (const TourStep &step : tour.steps()) {
            for (const QString &file : step.changeFiles)
                QVERIFY2(project->forMe.contains(file), qPrintable(file));
            if (step.done == TourCondition::FileShown)
                QVERIFY2(files.contains(step.value), qPrintable(step.value));
        }
        QVERIFY(!PracticeProject::fromJson(R"({"history":[]})"));
        // A generated file that isn't there makes the project unreadable rather than quietly empty.
        QVERIFY(!PracticeProject::fromJson(R"({"teammate":{"name":"a","email":"a@b"},"history":[{"author":{"name":"a","email":"a@b"},
            "title":"t","files":{"x.png":{"file":"no-such-file.png"}}}],"teammateStory":{"path":"a"},"teammateTitle":{"path":"b"}})"));
    }

    void theSampleFilesAreRealFilesOfTheirKind()
    {
        const std::optional<PracticeProject> project = PracticeProject::shipped(QStringLiteral("en"));
        QVERIFY(project);
        QMap<QString, QByteArray> last;
        qint64 total = 0;
        for (const PracticeSnapshot &snapshot : project->history) {
            for (auto file = snapshot.files.cbegin(); file != snapshot.files.cend(); ++file) {
                last.insert(file.key(), file.value());
                total += file.value().size();
            }
        }
        QVERIFY(total < 512 * 1024); // small: the whole history
        QVERIFY(last.value(QStringLiteral("art/Cover.png")).startsWith("\x89PNG"));
        QVERIFY(last.value(QStringLiteral("Assets/Textures/Bricks.png")).startsWith("\x89PNG"));
        QVERIFY(last.value(QStringLiteral("audio/Waves.wav")).startsWith("RIFF"));
        const std::optional<MidiSong> theme = readMidi(last.value(QStringLiteral("music/Theme.mid")));
        QVERIFY(theme && theme->notes.size() > 10);
        QVERIFY(ShaderGraphs::parse(last.value(QStringLiteral("Assets/Shaders/Water.shadergraph"))).ok);
        QVERIFY(UnityMaterials::parse(last.value(QStringLiteral("Assets/Materials/Lighthouse.mat"))).ok);
        QVERIFY(last.value(QStringLiteral("Assets/Models/Lighthouse.obj")).contains("usemtl Lighthouse"));
        // The material points at its texture, and the texture's .meta gives that id.
        const QString textureId = UnityMaterials::guidOfMeta(last.value(QStringLiteral("Assets/Textures/Bricks.png.meta")));
        QVERIFY(!textureId.isEmpty());
        QVERIFY(last.value(QStringLiteral("Assets/Materials/Lighthouse.mat")).contains(textureId.toUtf8()));
        const QString shaderId = UnityMaterials::guidOfMeta(last.value(QStringLiteral("Assets/Shaders/Water.shadergraph.meta")));
        QVERIFY(last.value(QStringLiteral("Assets/Materials/Water.mat")).contains(shaderId.toUtf8()));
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
        runOk(service.makePracticeProject(*project, folder, online, true));

        QVERIFY(PracticeProject::isPractice(folder));
        QCOMPARE(gitIn(folder, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("origin/main")}).toInt(),
                 int(project->history.size()) - 1); // one snapshot is on stormy-theme
        QCOMPARE(gitIn(folder, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("origin/stormy-theme")}), QStringLiteral("5"));
        QCOMPARE(gitIn(folder, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an")}), QStringLiteral("Lin Park"));
        QFile title(QDir(folder).filePath(QStringLiteral("title.txt")));
        QVERIFY(title.open(QIODevice::ReadOnly));
        QCOMPARE(title.readAll(), QByteArray("The Lighthouse Keeper's Cat"));

        // Again into a used folder: refused. Again elsewhere: the online copy GitEase made is replaced.
        const auto refused = track(service.makePracticeProject(*project, folder, online, true));
        QTRY_VERIFY(refused->finished);
        QVERIFY(!refused->succeeded());
        runOk(service.makePracticeProject(*project, QDir(place.path()).filePath(QStringLiteral("again")), online, true));

        // Never a folder GitEase didn't make.
        const QString someoneElses = QDir(place.path()).filePath(QStringLiteral("someone else's"));
        QVERIFY(QDir().mkpath(someoneElses));
        const auto kept = track(service.makePracticeProject(*project, QDir(place.path()).filePath(QStringLiteral("third")), someoneElses, true));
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
        runOk(service.makePracticeProject(*project, folder, online, true));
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

    void sampleProjectsAreMadeAndKept()
    {
        const QList<SampleProject> samples = SampleProject::shipped(QStringLiteral("en"));
        QCOMPARE(samples.size(), 3);
        QSet<QString> ids;
        for (const SampleProject &sample : samples) {
            QVERIFY2(!ids.contains(sample.id), qPrintable(sample.id));
            ids.insert(sample.id);
            QVERIFY2(!sample.description.isEmpty() && !sample.project.history.isEmpty(), qPrintable(sample.id));
        }
        QVERIFY(SampleProject::fromJson("not json").isEmpty());
        QVERIFY(SampleProject::fromJson(R"({"samples":[{"id":"x","title":"X","fromPractice":true}]})").isEmpty()); // no practice given

        QTemporaryDir place;
        GitService service(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        for (const SampleProject &sample : samples) {
            const QString folder = QDir(place.path()).filePath(sample.title);
            runOk(service.makePracticeProject(sample.project, folder, QDir(place.path()).filePath(sample.id + QStringLiteral(".git")), false));
            // The person's to keep: never marked as the practice project, which goes once closed.
            QVERIFY2(!PracticeProject::isPractice(folder), qPrintable(sample.id));
            QVERIFY2(QFileInfo::exists(QDir(folder).filePath(QStringLiteral("README.txt"))), qPrintable(sample.id));
        }

        // The story's versions both changed the same line: bringing the ending in clashes.
        const QString story = QDir(place.path()).filePath(samples.at(0).title);
        gitIn(story, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Learner")});
        gitIn(story, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("learner@example.com")});
        QCOMPARE(gitIn(story, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("origin/happy-ending")}), QStringLiteral("3"));
        QProcess merge;
        merge.setWorkingDirectory(story);
        merge.start(TempRepo::gitPath(), {QStringLiteral("merge"), QStringLiteral("--no-edit"), QStringLiteral("origin/happy-ending")});
        QVERIFY(merge.waitForFinished(30000));
        QVERIFY(merge.exitCode() != 0);
        QVERIFY(gitIn(story, {QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("--diff-filter=U")}).contains(QLatin1String("chapter-3.txt")));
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
