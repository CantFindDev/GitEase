#include "core/notes/Notes.h"
#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/history/TimelineLayout.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

const Snapshot *findSnapshot(const Timeline &timeline, const QString &subject)
{
    for (const TimelineRow &row : timeline.rows) {
        if (row.snapshot.subject == subject)
            return &row.snapshot;
    }
    return nullptr;
}

const FileChange *findFile(const QList<FileChange> &files, const QString &path)
{
    for (const FileChange &file : files) {
        if (file.path == path)
            return &file;
    }
    return nullptr;
}

} // namespace

class TestHistory : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
        QVERIFY2(Localization::instance().load(QStringLiteral("en")), "resources/i18n/en.json not found");
    }

    void init()
    {
        m_repo = std::make_unique<TempRepo>(QStringLiteral("zaman çizelgesi"));
        QVERIFY(m_repo->isValid());
        // main: "First snapshot" -> "Story edit" -> merge; cover-ideas: "Orange cover" -> "Notes"
        m_repo->writeFile(QStringLiteral("story.txt"), "one\n");
        m_repo->writeFile(QStringLiteral("art/logo.png"), QByteArray("\x89PNG-blue", 9));
        m_repo->commitAll(QStringLiteral("First snapshot"));
        m_repo->git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("cover-ideas")});
        m_repo->writeFile(QStringLiteral("art/logo.png"), QByteArray("\x89PNG-orange", 11));
        m_repo->commitAll(QStringLiteral("Orange cover"));
        m_repo->writeFile(QStringLiteral("notes ğ.txt"), "fikir\n");
        m_repo->commitAll(QStringLiteral("Notes"));
        m_repo->git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")});
        m_repo->writeFile(QStringLiteral("story.txt"), "one\ntwo\n");
        m_repo->commitAll(QStringLiteral("Story edit"));
        m_repo->git({QStringLiteral("merge"), QStringLiteral("-q"), QStringLiteral("--no-ff"), QStringLiteral("-m"),
                     QStringLiteral("Merge branch 'cover-ideas'"), QStringLiteral("cover-ideas")});

        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        const auto opened = track(m_service->openRepository(m_repo->root()));
        QTRY_VERIFY_WITH_TIMEOUT(opened->finished, 30000);
        QVERIFY2(opened->succeeded(), qPrintable(opened->error.details));
    }

    void cleanup()
    {
        m_service.reset();
        m_repo.reset();
    }

    void allVersionsTimeline()
    {
        const Timeline timeline = loadTimeline(true);
        QCOMPARE(timeline.rows.size(), 4); // the merge snapshot itself is not shown
        QCOMPARE(timeline.lanes.size(), 2);
        QCOMPARE(timeline.columnCount, 2);
        QCOMPARE(rowOf(timeline, QStringLiteral("Merge branch 'cover-ideas'")), -1);

        const TimelineLane &main = timeline.lanes[0];
        QCOMPARE(main.name, QStringLiteral("main"));
        QVERIFY(main.isCurrent);
        QCOMPARE(main.column, 0);

        const int notesRow = rowOf(timeline, QStringLiteral("Notes"));
        const int orangeRow = rowOf(timeline, QStringLiteral("Orange cover"));
        QCOMPARE(timeline.lanes[timeline.rows[orangeRow].lane].name, QStringLiteral("cover-ideas"));
        QVERIFY(timeline.arrows.contains(TimelineArrow{TimelineArrow::Kind::BroughtIn, notesRow, 1, 0}));
        QVERIFY(timeline.arrows.contains(TimelineArrow{TimelineArrow::Kind::Started, orangeRow, 0, 1}));
        QCOMPARE(timeline.headRow, rowOf(timeline, QStringLiteral("Story edit")));

        for (const TimelineRow &row : timeline.rows)
            QVERIFY(!row.notUploaded); // no online copy at all: nothing is marked
    }

    void activityCountsEveryVersionsSnapshots()
    {
        // Work put aside and a safety copy are nobody's snapshots, and bringing a version in isn't one.
        m_repo->writeFile(QStringLiteral("story.txt"), "unsaved\n");
        refresh();
        const auto aside = track(m_service->putAside());
        QTRY_VERIFY_WITH_TIMEOUT(aside->finished, 30000);
        QVERIFY2(aside->succeeded(), qPrintable(aside->error.details));

        QList<Snapshot> snapshots;
        const auto outcome = track(m_service->loadActivity([&](const QList<Snapshot> &loaded) { snapshots = loaded; }));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        QStringList titles;
        for (const Snapshot &snapshot : snapshots) {
            titles.append(snapshot.subject);
            QVERIFY(!snapshot.isMerge());
            QVERIFY(!snapshot.authorEmail.isEmpty());
            QVERIFY(snapshot.when.isValid());
        }
        titles.sort();
        QCOMPARE(titles, (QStringList{QStringLiteral("First snapshot"), QStringLiteral("Notes"), QStringLiteral("Orange cover"),
                                      QStringLiteral("Story edit")}));
    }

    void historyOfThisVersionIsOneLine()
    {
        const Timeline timeline = loadTimeline(false);
        // Everything main is built from, brought-in snapshots included; the merge itself is hidden.
        QCOMPARE(timeline.rows.size(), 4);
        QCOMPARE(timeline.lanes.size(), 1);
        QCOMPARE(timeline.columnCount, 1);
        QVERIFY(timeline.arrows.isEmpty());
        QCOMPARE(timeline.lanes[0].name, QStringLiteral("main"));
        QVERIFY(timeline.lanes[0].isCurrent);
        QCOMPARE(timeline.lanes[0].colorIndex, 0);
        for (const TimelineRow &row : timeline.rows)
            QCOMPARE(row.lane, 0);
        QCOMPARE(timeline.rows[rowOf(timeline, QStringLiteral("Notes"))].cameFrom, QStringLiteral("cover-ideas"));
        QCOMPARE(timeline.rows[rowOf(timeline, QStringLiteral("Orange cover"))].cameFrom, QStringLiteral("cover-ideas"));
        QVERIFY(timeline.rows[rowOf(timeline, QStringLiteral("Story edit"))].cameFrom.isEmpty());
        QVERIFY(timeline.rows[rowOf(timeline, QStringLiteral("First snapshot"))].cameFrom.isEmpty());
        QCOMPARE(timeline.headRow, rowOf(timeline, QStringLiteral("Story edit")));
    }

    void historyOfAnotherVersionKeepsItsColor()
    {
        const Timeline before = loadTimeline(true);
        const int coverColor = before.lanes[before.rows[rowOf(before, QStringLiteral("Notes"))].lane].colorIndex;

        m_repo->git({QStringLiteral("checkout"), QStringLiteral("-q"), copyOf(QStringLiteral("cover-ideas"))});
        refresh();
        const Timeline timeline = loadTimeline(false);
        QCOMPARE(timeline.rows.size(), 3); // Notes, Orange cover, First snapshot
        QCOMPARE(rowOf(timeline, QStringLiteral("Story edit")), -1);
        QCOMPARE(timeline.lanes[0].name, QStringLiteral("cover-ideas"));
        QCOMPARE(timeline.lanes[0].colorIndex, coverColor); // same color as in "All versions" while on main
        QCOMPARE(timeline.rows[rowOf(timeline, QStringLiteral("First snapshot"))].cameFrom, QStringLiteral("main"));
        QCOMPARE(timeline.headRow, rowOf(timeline, QStringLiteral("Notes")));

        const Timeline all = loadTimeline(true);
        QCOMPARE(all.lanes[all.rows[rowOf(all, QStringLiteral("Notes"))].lane].colorIndex, coverColor);
    }

    void notUploadedSnapshotsAreMarked()
    {
        QTemporaryDir remoteDir;
        QVERIFY(remoteDir.isValid());
        const QString remote = remoteDir.filePath(QStringLiteral("online kopya.git"));
        m_repo->git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), remote});
        m_repo->git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), remote});
        m_repo->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), copyOf(QStringLiteral("main")) + QStringLiteral(":main")});
        m_repo->writeFile(QStringLiteral("story.txt"), "one\ntwo\nthree\n");
        m_repo->commitAll(QStringLiteral("Not uploaded yet"));
        refresh();

        const Timeline timeline = loadTimeline(true);
        for (const TimelineRow &row : timeline.rows)
            QCOMPARE(row.notUploaded, row.snapshot.subject == QLatin1StringView("Not uploaded yet"));
    }

    void aTitleAndDescriptionComeBackApart()
    {
        // The composer joins them with a blank line, which is how Git tells a subject from a body.
        // That is what lets History and a graph card show the title on its own.
        m_repo->writeFile(QStringLiteral("story.txt"), "two\n");
        refresh();
        const RepoStatus status = m_service->state()->status();
        const QString title = QStringLiteral("Rewrote the opening");
        const QString body = QStringLiteral("It dragged.\nThe second line stays in the body.");
        const auto saved = track(m_service->saveSnapshot(title + QStringLiteral("\n\n") + body, status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));

        const Timeline timeline = loadTimeline(false);
        const Snapshot *snapshot = findSnapshot(timeline, title);
        QVERIFY2(snapshot, "the title on its own should be the subject");
        QCOMPARE(snapshot->subject, title);
        // The description keeps the whole thing, so nothing the person wrote is lost.
        QVERIFY(snapshot->description.startsWith(title));
        QVERIFY2(snapshot->description.contains(body), qPrintable(snapshot->description));
        // The detail panel shows everything after the first line; that has to be the body alone.
        QCOMPARE(snapshot->description.section(QLatin1Char('\n'), 1).trimmed(), body);
    }

    void aTitleOnItsOwnHasNoBody()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "three\n");
        refresh();
        const RepoStatus status = m_service->state()->status();
        const auto saved = track(m_service->saveSnapshot(QStringLiteral("Just a title"), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));

        // The timeline has to outlive the pointer: findSnapshot points into its rows.
        const Timeline timeline = loadTimeline(false);
        const Snapshot *snapshot = findSnapshot(timeline, QStringLiteral("Just a title"));
        QVERIFY(snapshot);
        QCOMPARE(snapshot->subject, QStringLiteral("Just a title"));
        QVERIFY(snapshot->description.section(QLatin1Char('\n'), 1).trimmed().isEmpty());
    }

    void snapshotFiles()
    {
        const Timeline timeline = loadTimeline(true);

        const QList<FileChange> first = loadFiles(*findSnapshot(timeline, QStringLiteral("First snapshot")));
        QCOMPARE(first.size(), 2);
        QCOMPARE(findFile(first, QStringLiteral("story.txt"))->kind, ChangeKind::New);

        const QList<FileChange> notes = loadFiles(*findSnapshot(timeline, QStringLiteral("Notes")));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().path, QStringLiteral("notes ğ.txt"));
        QCOMPARE(notes.first().kind, ChangeKind::New);

        // A merge (not shown on the timeline) still lists what it brought in, compared with the version it continued.
        Snapshot mergeSnapshot;
        mergeSnapshot.id = QString::fromLatin1(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed());
        mergeSnapshot.parents = {QString::fromLatin1(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD^1")}).trimmed()),
                                 QString::fromLatin1(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD^2")}).trimmed())};
        const QList<FileChange> merge = loadFiles(mergeSnapshot);
        QCOMPARE(merge.size(), 2);
        QCOMPARE(findFile(merge, QStringLiteral("art/logo.png"))->kind, ChangeKind::Modified);
        QCOMPARE(findFile(merge, QStringLiteral("notes ğ.txt"))->kind, ChangeKind::New);
    }

    void snapshotPreviews()
    {
        const Timeline timeline = loadTimeline(true);

        const Snapshot orange = *findSnapshot(timeline, QStringLiteral("Orange cover"));
        const FileDiff image = loadDiff(orange, loadFiles(orange).first());
        QCOMPARE(image.kind, FileDiff::Kind::Image);
        QCOMPARE(image.beforeData, QByteArray("\x89PNG-blue", 9));
        QCOMPARE(image.afterData, QByteArray("\x89PNG-orange", 11));

        const Snapshot first = *findSnapshot(timeline, QStringLiteral("First snapshot"));
        const FileDiff added = loadDiff(first, *findFile(loadFiles(first), QStringLiteral("story.txt")));
        QCOMPARE(added.kind, FileDiff::Kind::Text);
        QCOMPARE(added.hunks.first().lines.first().text, QStringLiteral("one"));

        const Snapshot edit = *findSnapshot(timeline, QStringLiteral("Story edit"));
        const FileDiff text = loadDiff(edit, loadFiles(edit).first());
        QCOMPARE(text.kind, FileDiff::Kind::Text);
        QVERIFY(std::any_of(text.hunks.first().lines.cbegin(), text.hunks.first().lines.cend(), [](const DiffLine &line) {
            return line.type == DiffLine::Type::Added && line.text == QLatin1StringView("two");
        }));
    }

    void fixesAnOlderSnapshotsWordingAndKeepsEverythingElse()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chaptr one"));
        m_repo->writeFile(QStringLiteral("b.txt"), "b\n");
        m_repo->commitAll(QStringLiteral("Chapter two\n\nWith a body."));
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "work in progress\n");
        m_repo->git({QStringLiteral("add"), QStringLiteral("unsaved.txt")});
        refresh();
        const QByteArray oldHead = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed();
        const QByteArray oldTree = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD^{tree}")}).trimmed();
        const QByteArray author = m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an %ae %at"), QStringLiteral("HEAD~1")});

        const Snapshot target = *findSnapshot(loadTimeline(false), QStringLiteral("Chaptr one"));
        QString before, after;
        const auto fixed = track(m_service->fixSnapshotWording(target, QStringLiteral("Chapter one\n\nFixed."),
                                                               [&](const QString &b, const QString &a) { before = b; after = a; }));
        QTRY_VERIFY_WITH_TIMEOUT(fixed->finished, 30000);
        QVERIFY2(fixed->succeeded(), qPrintable(fixed->error.title() + fixed->error.details));

        QCOMPARE(before.toLatin1(), oldHead);
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), after.toLatin1());
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD^{tree}")}).trimmed(), oldTree);
        QCOMPARE(m_repo->git({QStringLiteral("log"), QStringLiteral("-2"), QStringLiteral("--format=%B%x00")}),
                 QByteArray("Chapter two\n\nWith a body.\n\0\nChapter one\n\nFixed.\n\0\n", 50));
        QCOMPARE(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an %ae %at"), QStringLiteral("HEAD~1")}), author);
        QCOMPARE(m_repo->git({QStringLiteral("status"), QStringLiteral("--porcelain")}).trimmed(), QByteArray("A  unsaved.txt"));
        QVERIFY(!m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-wording/")}).isEmpty());

        const auto undone = track(m_service->undoFixWording(QStringLiteral("main"), after, before));
        QTRY_VERIFY_WITH_TIMEOUT(undone->finished, 30000);
        QVERIFY(undone->succeeded());
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), oldHead);
    }

    void refusesToRewordAcrossABringIn()
    {
        const Snapshot target = *findSnapshot(loadTimeline(false), QStringLiteral("Story edit"));
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        const auto fixed = track(m_service->fixSnapshotWording(target, QStringLiteral("Story edited")));
        QTRY_VERIFY_WITH_TIMEOUT(fixed->finished, 30000);
        QVERIFY(!fixed->succeeded());
        QCOMPARE(fixed->error.id, QStringLiteral("guard_wordingAcrossBringIn"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
    }

    void reversingASnapshotSavesANewOneAndKeepsUnsavedWork()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        m_repo->writeFile(QStringLiteral("other.txt"), "x\n");
        m_repo->commitAll(QStringLiteral("Other"));
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "work in progress\n");
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed();

        const Snapshot red = *findSnapshot(loadTimeline(false), QStringLiteral("Red cover"));
        const auto reversed = track(m_service->reverseSnapshot(red));
        QTRY_VERIFY_WITH_TIMEOUT(reversed->finished, 30000);
        QVERIFY2(reversed->succeeded(), qPrintable(reversed->error.title() + reversed->error.details));

        QCOMPARE(m_repo->readFile(QStringLiteral("cover.txt")), QByteArray("blue\n"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}).trimmed(), head);
        QCOMPARE(m_repo->readFile(QStringLiteral("unsaved.txt")), QByteArray("work in progress\n"));
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}))
                    .contains(QStringLiteral("Red cover")));
    }

    void aReversalThatClashesChangesNothing()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "green\n");
        m_repo->commitAll(QStringLiteral("Green cover"));
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "keep me\n");
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const Snapshot red = *findSnapshot(loadTimeline(false), QStringLiteral("Red cover"));
        const auto reversed = track(m_service->reverseSnapshot(red));
        QTRY_VERIFY_WITH_TIMEOUT(reversed->finished, 30000);
        QVERIFY(!reversed->succeeded());
        QCOMPARE(reversed->error.id, QStringLiteral("guard_reverseClashes"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
        QCOMPARE(m_repo->readFile(QStringLiteral("cover.txt")), QByteArray("green\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("unsaved.txt")), QByteArray("keep me\n"));
        QVERIFY(!m_repo->exists(QStringLiteral(".git/REVERT_HEAD")));
    }

    void rewindingMakesAnOlderSnapshotTheLatestAndUndoPutsEverythingBack()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        m_repo->writeFile(QStringLiteral("other.txt"), "x\n");
        m_repo->commitAll(QStringLiteral("Other"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "unsaved green\n");
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed();

        const Snapshot blue = *findSnapshot(loadTimeline(false), QStringLiteral("Blue cover"));
        QString before, after;
        const auto rewound = track(m_service->rewindVersion(blue, [&](const QString &b, const QString &a) { before = b; after = a; }));
        QTRY_VERIFY_WITH_TIMEOUT(rewound->finished, 30000);
        QVERIFY2(rewound->succeeded(), qPrintable(rewound->error.title() + rewound->error.details));

        QCOMPARE(before.toLatin1(), head);
        QCOMPARE(after, blue.id);
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), blue.id.toLatin1());
        QVERIFY(m_repo->git({QStringLiteral("symbolic-ref"), QStringLiteral("--short"), QStringLiteral("HEAD")}).trimmed().endsWith("main"));
        QCOMPARE(m_repo->readFile(QStringLiteral("cover.txt")), QByteArray("blue\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("other.txt")));
        QVERIFY(m_repo->git({QStringLiteral("status"), QStringLiteral("--porcelain")}).trimmed().isEmpty());
        QCOMPARE(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-rewind/")}).trimmed(), head);

        const auto undone = track(m_service->undoRewind(QStringLiteral("main"), after, before));
        QTRY_VERIFY_WITH_TIMEOUT(undone->finished, 30000);
        QVERIFY2(undone->succeeded(), qPrintable(undone->error.title() + undone->error.details));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), head);
        QCOMPARE(m_repo->readFile(QStringLiteral("cover.txt")), QByteArray("unsaved green\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("other.txt")), QByteArray("x\n"));
    }

    void rewindingKeepsTheSnapshotsItTakesOffAsASafetyBackup()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->writeFile(QStringLiteral("other.txt"), "x\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        refresh();
        const QByteArray tree = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD^{tree}")}).trimmed();

        const Snapshot blue = *findSnapshot(loadTimeline(false), QStringLiteral("Blue cover"));
        const auto rewound = track(m_service->rewindVersion(blue));
        QTRY_VERIFY_WITH_TIMEOUT(rewound->finished, 30000);
        QVERIFY2(rewound->succeeded(), qPrintable(rewound->error.title() + rewound->error.details));

        const QList<PutAsideEntry> kept = m_service->state()->putAside();
        const auto backup = std::find_if(kept.cbegin(), kept.cend(), [](const PutAsideEntry &entry) { return entry.reason == QLatin1StringView("rewound"); });
        QVERIFY(backup != kept.cend());
        QCOMPARE(backup->kind, PutAsideEntry::Kind::Backup);
        QCOMPARE(backup->baseId, blue.id);
        QCOMPARE(backup->versionName, QStringLiteral("main"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), backup->id + QStringLiteral("^{tree}")}).trimmed(), tree);
    }

    void undoingARewindIsRefusedOnceSomethingWasSavedSince()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        refresh();
        const Snapshot blue = *findSnapshot(loadTimeline(false), QStringLiteral("Blue cover"));
        QString before, after;
        const auto rewound = track(m_service->rewindVersion(blue, [&](const QString &b, const QString &a) { before = b; after = a; }));
        QTRY_VERIFY_WITH_TIMEOUT(rewound->finished, 30000);
        QVERIFY2(rewound->succeeded(), qPrintable(rewound->error.title() + rewound->error.details));

        m_repo->writeFile(QStringLiteral("cover.txt"), "yellow\n");
        m_repo->commitAll(QStringLiteral("Yellow cover"));
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        const auto undone = track(m_service->undoRewind(QStringLiteral("main"), after, before));
        QTRY_VERIFY_WITH_TIMEOUT(undone->finished, 30000);
        QVERIFY(!undone->succeeded());
        QCOMPARE(undone->error.id, QStringLiteral("guard_rewindUndoTooLate"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
    }

    void rewindingIsRefusedWhenALaterSnapshotIsOnline()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "keep me\n");
        m_repo->git({QStringLiteral("update-ref"), QStringLiteral("refs/remotes/origin/main"), QStringLiteral("HEAD")});
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const Snapshot blue = *findSnapshot(loadTimeline(false), QStringLiteral("Blue cover"));
        const auto rewound = track(m_service->rewindVersion(blue));
        QTRY_VERIFY_WITH_TIMEOUT(rewound->finished, 30000);
        QVERIFY(!rewound->succeeded());
        QCOMPARE(rewound->error.id, QStringLiteral("guard_rewindAlreadyOnline"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
        QCOMPARE(m_repo->readFile(QStringLiteral("unsaved.txt")), QByteArray("keep me\n"));
        QVERIFY(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-rewind/")}).isEmpty());
    }

    void rewindingWhileVisitingCarriesOnFromTheVisitedSnapshot()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "blue\n");
        m_repo->commitAll(QStringLiteral("Blue cover"));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(QStringLiteral("Red cover"));
        refresh();
        const Snapshot blue = *findSnapshot(loadTimeline(false), QStringLiteral("Blue cover"));
        const auto visited = track(m_service->visitSnapshot(blue));
        QTRY_VERIFY_WITH_TIMEOUT(visited->finished, 30000);
        QVERIFY2(visited->succeeded(), qPrintable(visited->error.title() + visited->error.details));

        const auto rewound = track(m_service->rewindVersion(blue));
        QTRY_VERIFY_WITH_TIMEOUT(rewound->finished, 30000);
        QVERIFY2(rewound->succeeded(), qPrintable(rewound->error.title() + rewound->error.details));
        QVERIFY(m_repo->git({QStringLiteral("symbolic-ref"), QStringLiteral("--short"), QStringLiteral("HEAD")}).trimmed().endsWith("main"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), blue.id.toLatin1());
        QCOMPARE(m_repo->readFile(QStringLiteral("cover.txt")), QByteArray("blue\n"));
        QVERIFY(!m_service->state()->status().isVisiting());
    }

    void savesAndRemovesASoundTag()
    {
        QTemporaryDir dir;
        const QString sound = dir.filePath(QStringLiteral("ding.WAV"));
        QFile file(sound);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("RIFF-not-really");
        file.close();
        const QString userId = noteUserId(QString::fromUtf8(m_repo->git({QStringLiteral("config"), QStringLiteral("user.email")})).trimmed());
        const QString path = QStringLiteral(".gitease/tags/") + userId + QStringLiteral(".wav");

        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const auto saved = track(m_service->saveProducerTag(sound));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.title() + saved->error.details));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head); // no snapshot
        QCOMPARE(sharedFiles(QStringLiteral("tags")), QStringList{SharedRecords::sharedPathOf(path)});
        QFile copy(SharedRecords::settingsFile(m_repo->root(), SharedRecords::sharedPathOf(path)));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("RIFF-not-really"));
        copy.close(); // Windows keeps an open file from being removed

        const auto removed = track(m_service->saveProducerTag(QString()));
        QTRY_VERIFY_WITH_TIMEOUT(removed->finished, 30000);
        QVERIFY(removed->succeeded());
        QVERIFY(sharedFiles(QStringLiteral("tags")).isEmpty());
        QVERIFY(!QFileInfo::exists(copy.fileName()));
        QVERIFY(!m_repo->exists(path));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
    }

    void restoreFileMakesANewSnapshotAndKeepsHistory()
    {
        const Timeline timeline = loadTimeline(true);
        const Snapshot first = *findSnapshot(timeline, QStringLiteral("First snapshot"));
        m_repo->writeFile(QStringLiteral("unrelated.txt"), "work in progress\n"); // must stay unsaved
        const QByteArray headBefore = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const auto restored = track(m_service->restoreFileFromSnapshot(first, QStringLiteral("story.txt")));
        QTRY_VERIFY_WITH_TIMEOUT(restored->finished, 30000);
        QVERIFY2(restored->succeeded(), qPrintable(restored->error.details));

        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("one\n"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}), headBefore); // appended, not rewritten
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}))
                    .startsWith(QStringLiteral("Restored \"story.txt\"")));
        QCOMPARE(m_repo->git({QStringLiteral("show"), QStringLiteral("--name-only"), QStringLiteral("--format="), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("story.txt"));
        QCOMPARE(m_repo->git({QStringLiteral("status"), QStringLiteral("--porcelain")}).trimmed(), QByteArray("?? unrelated.txt"));
        QVERIFY(!m_repo->git({QStringLiteral("for-each-ref"), SafetyPoints::kRefPrefix}).isEmpty());
    }

    void restoreSeveralFilesMakesOneSnapshot()
    {
        const Timeline timeline = loadTimeline(true);
        const Snapshot first = *findSnapshot(timeline, QStringLiteral("First snapshot"));
        const QByteArray headBefore = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const auto restored = track(m_service->restoreFilesFromSnapshot(first, {QStringLiteral("story.txt"), QStringLiteral("art/logo.png")}));
        QTRY_VERIFY_WITH_TIMEOUT(restored->finished, 30000);
        QVERIFY2(restored->succeeded(), qPrintable(restored->error.details));

        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("one\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/logo.png")), QByteArray("\x89PNG-blue", 9));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}), headBefore);
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}))
                    .startsWith(QStringLiteral("Restored 2 files")));
    }

    void restoringAnIdenticalFileSaysSo()
    {
        const Timeline timeline = loadTimeline(true);
        const Snapshot edit = *findSnapshot(timeline, QStringLiteral("Story edit"));
        const auto restored = track(m_service->restoreFileFromSnapshot(edit, QStringLiteral("story.txt")));
        QTRY_VERIFY_WITH_TIMEOUT(restored->finished, 30000);
        QCOMPARE(restored->error.kind, UserFacingError::Kind::NotAllowed);
    }

    void aNoteMakesNoSnapshotAndIsListedUnderItsTarget()
    {
        const Timeline before = loadTimeline(false);
        const Snapshot *story = findSnapshot(before, QStringLiteral("Story edit"));
        QVERIFY(story);
        m_repo->writeFile(QStringLiteral("story.txt"), "one\ntwo\nunsaved\n");
        refresh();
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const auto added = track(m_service->addNote(*story, QStringLiteral("story.txt"), QStringLiteral("  Needs a third line  ")));
        QTRY_VERIFY_WITH_TIMEOUT(added->finished, 30000);
        QVERIFY2(added->succeeded(), qPrintable(added->error.details));

        const Timeline after = loadTimeline(false);
        QCOMPARE(after.rows.size(), before.rows.size());
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
        QVERIFY(m_repo->git({QStringLiteral("ls-files"), QStringLiteral(".gitease")}).isEmpty());
        QCOMPARE(m_service->state()->status().sharedCommit,
                 QString::fromUtf8(m_repo->git({QStringLiteral("rev-parse"), QString(SharedRecords::kRef)})).trimmed());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("one\ntwo\nunsaved\n"));
        QVERIFY(findFile(m_service->state()->status().files, QStringLiteral("story.txt")));

        NoteSources sources;
        const auto loaded = track(m_service->loadNotes([&sources](const NoteSources &result) { sources = result; }));
        QTRY_VERIFY_WITH_TIMEOUT(loaded->finished, 30000);
        QVERIFY(loaded->succeeded());
        QCOMPARE(sources.files.size(), 1);
        QVERIFY(isNotePath(sources.files.first().first));
        QCOMPARE(sources.files.first().second.targetCommit, story->id);

        QList<Snapshot> history;
        for (const TimelineRow &row : after.rows)
            history.append(row.snapshot);
        const QList<Note> notes = groupNotes(sources.files, sources.addedIn, history).value(story->id);
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().text, QStringLiteral("Needs a third line"));
        QCOMPARE(notes.first().file, QStringLiteral("story.txt"));
    }

    void aNoteCanBeEditedDeletedAndSavedWithASnapshot()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        const auto notesOn = [this](const QString &subject) {
            NoteSources sources;
            const auto loaded = track(m_service->loadNotes([&sources](const NoteSources &result) { sources = result; }));
            [&] { QTRY_VERIFY_WITH_TIMEOUT(loaded->finished, 30000); }();
            QList<Snapshot> history;
            for (const TimelineRow &row : loadTimeline(false).rows)
                history.append(row.snapshot);
            const Snapshot *target = nullptr;
            for (const Snapshot &snapshot : history) {
                if (snapshot.subject == subject)
                    target = &snapshot;
            }
            return target ? groupNotes(sources.files, sources.addedIn, history).value(target->id) : QList<Note>();
        };

        const Snapshot story = *findSnapshot(loadTimeline(false), QStringLiteral("Story edit"));
        runOk(m_service->addNote(story, {}, QStringLiteral("First words"), {QStringLiteral("someone")}));
        QList<Note> notes = notesOn(QStringLiteral("Story edit"));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().mentions, QStringList{QStringLiteral("someone")});

        runOk(m_service->editNote(notes.first(), QStringLiteral("Better words")));
        notes = notesOn(QStringLiteral("Story edit"));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().text, QStringLiteral("Better words"));
        QVERIFY(notes.first().edited);

        runOk(m_service->deleteNote(notes.first()));
        QVERIFY(notesOn(QStringLiteral("Story edit")).isEmpty());
        QVERIFY(m_repo->git({QStringLiteral("ls-files"), QStringLiteral(".gitease")}).isEmpty());
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("Merge branch 'cover-ideas'")); // none of it made a snapshot

        m_repo->writeFile(QStringLiteral("story.txt"), "one\ntwo\nthree\n");
        refresh();
        runOk(m_service->saveSnapshot(QStringLiteral("Third line"), {*findFile(m_service->state()->status().files, QStringLiteral("story.txt"))},
                                      QStringLiteral("Please read this one"), {QString(kEveryoneMention)}));
        QCOMPARE(m_repo->git({QStringLiteral("show"), QStringLiteral("--name-only"), QStringLiteral("--format="), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("story.txt"));
        notes = notesOn(QStringLiteral("Third line"));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().text, QStringLiteral("Please read this one"));
        QCOMPARE(notes.first().mentions, QStringList{QString(kEveryoneMention)});
    }

    void anEmptyNoteIsRefused()
    {
        const Timeline timeline = loadTimeline(false);
        const Snapshot *story = findSnapshot(timeline, QStringLiteral("Story edit"));
        QVERIFY(story);
        const auto added = track(m_service->addNote(*story, {}, QStringLiteral("   ")));
        QTRY_VERIFY_WITH_TIMEOUT(added->finished, 30000);
        QVERIFY(!added->succeeded());
    }

    void aFileNoteWaitsForTheNextSaveOfItsFile()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        m_repo->writeFile(QStringLiteral("story.txt"), "one\ntwo\nending\n");
        m_repo->writeFile(QStringLiteral("other.txt"), "other\n");
        refresh();
        runOk(m_service->holdFileNote(QStringLiteral("story.txt"), QStringLiteral("Check the ending")));

        const RepositoryState &state = *m_service->state();
        QCOMPARE(state.pendingNotes().size(), 1);
        QCOMPARE(state.pendingNotes().first().file, QStringLiteral("story.txt"));
        QVERIFY(state.pendingNotes().first().snapshotId.isEmpty());
        for (const FileChange &file : state.status().files)
            QVERIFY(!isNotePath(file.path));

        QVERIFY(!m_repo->exists(QStringLiteral(".gitease"))); // it waits on this computer, not in the project

        runOk(m_service->saveSnapshot(QStringLiteral("Other"), {*findFile(state.status().files, QStringLiteral("other.txt"))}));
        QCOMPARE(state.pendingNotes().size(), 1);
        QVERIFY(m_repo->git({QStringLiteral("ls-files"), QStringLiteral(".gitease")}).isEmpty());

        runOk(m_service->saveSnapshot(QStringLiteral("Ending"), {*findFile(state.status().files, QStringLiteral("story.txt"))}));
        QVERIFY(state.pendingNotes().isEmpty());
        QCOMPARE(m_repo->git({QStringLiteral("show"), QStringLiteral("--name-only"), QStringLiteral("--format="), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("story.txt"));
        NoteSources sources;
        runOk(m_service->loadNotes([&sources](const NoteSources &result) { sources = result; }));
        const Timeline timeline = loadTimeline(false);
        QList<Snapshot> history;
        for (const TimelineRow &row : timeline.rows)
            history.append(row.snapshot);
        const Snapshot *ending = findSnapshot(timeline, QStringLiteral("Ending"));
        QVERIFY(ending);
        const QList<Note> notes = groupNotes(sources.files, sources.addedIn, history).value(ending->id);
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes.first().file, QStringLiteral("story.txt"));
        QCOMPARE(notes.first().text, QStringLiteral("Check the ending"));
    }

    void tagsGoWithASaveAndChangeLater()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        const auto tagsOf = [this, &runOk](const QString &subject) {
            NoteSources sources;
            runOk(m_service->loadNotes([&sources](const NoteSources &result) { sources = result; }));
            const Timeline timeline = loadTimeline(false);
            QList<Snapshot> history;
            for (const TimelineRow &row : timeline.rows)
                history.append(row.snapshot);
            const Snapshot *target = findSnapshot(timeline, subject);
            NotesBySnapshot grouped = groupNotes(sources.files, sources.addedIn, history);
            const QHash<QString, QStringList> sets = takeTagSets(grouped);
            return target ? std::optional<QStringList>(sets.value(target->id)) : std::nullopt;
        };

        m_repo->writeFile(QStringLiteral("story.txt"), "tagged\n");
        refresh();
        const RepositoryState &state = *m_service->state();
        runOk(m_service->saveSnapshot(QStringLiteral("Tagged save"), {*findFile(state.status().files, QStringLiteral("story.txt"))}, {}, {},
                                      {QStringLiteral("in-review"), QStringLiteral("art")}));
        QCOMPARE(tagsOf(QStringLiteral("Tagged save")).value_or(QStringList()),
                 (QStringList{QStringLiteral("in-review"), QStringLiteral("art")}));
        QVERIFY(state.status().files.isEmpty());

        const Snapshot tagged = *findSnapshot(loadTimeline(false), QStringLiteral("Tagged save"));
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        runOk(m_service->setSnapshotTags(tagged, {QStringLiteral("done")}));
        QCOMPARE(tagsOf(QStringLiteral("Tagged save")).value_or(QStringList()), QStringList{QStringLiteral("done")});
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);

        runOk(m_service->setSnapshotTags(tagged, {}));
        QVERIFY(tagsOf(QStringLiteral("Tagged save")).value_or(QStringList{QStringLiteral("x")}).isEmpty());
    }

    void aWaitingNoteCanBeChangedOrRemoved()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        m_repo->writeFile(QStringLiteral("story.txt"), "changed\n");
        refresh();
        const RepositoryState &state = *m_service->state();
        runOk(m_service->holdFileNote(QStringLiteral("story.txt"), QStringLiteral("First words")));
        QCOMPARE(state.pendingNotes().size(), 1);
        const QByteArray headBefore = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        runOk(m_service->changeHeldNote(state.pendingNotes().first(), QStringLiteral("Better words")));
        QCOMPARE(state.pendingNotes().size(), 1);
        QCOMPARE(state.pendingNotes().first().text, QStringLiteral("Better words"));
        QVERIFY(!state.pendingNotes().first().edited);

        runOk(m_service->changeHeldNote(state.pendingNotes().first(), std::nullopt));
        QVERIFY(state.pendingNotes().isEmpty());
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), headBefore);
    }

    void notesAndTagsAreSavedWhenTheProjectIgnoresDotFiles()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        // Unreal projects often ignore every name starting with a dot, `.gitease/` included.
        m_repo->writeFile(QStringLiteral(".gitignore"), ".*\n!.gitignore\n");
        m_repo->commitAll(QStringLiteral("Ignore dot files"));
        refresh();
        const Snapshot story = *findSnapshot(loadTimeline(false), QStringLiteral("Story edit"));
        runOk(m_service->addNote(story, {}, QStringLiteral("Seen by the team")));
        runOk(m_service->setSnapshotTags(story, {QStringLiteral("done")}));

        m_repo->writeFile(QStringLiteral("story.txt"), "noted\n");
        refresh();
        const RepositoryState &state = *m_service->state();
        runOk(m_service->holdFileNote(QStringLiteral("story.txt"), QStringLiteral("Look at the ending")));
        runOk(m_service->saveSnapshot(QStringLiteral("Noted save"), {*findFile(state.status().files, QStringLiteral("story.txt"))}, {}, {},
                                      {QStringLiteral("art")}));
        QVERIFY(state.pendingNotes().isEmpty());
        QCOMPARE(sharedFiles(QStringLiteral("notes")).size(), 4); // the note, two tag sets, the file note
        QVERIFY(m_repo->git({QStringLiteral("ls-files"), QStringLiteral(".gitease")}).isEmpty());
    }

    void theNotesFolderIsPutBackWhenChangedByHand()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        // A note an older GitEase saved in the snapshots.
        NoteFile old;
        old.author = QStringLiteral("Ada");
        old.userId = QStringLiteral("ada");
        old.createdAt = QDateTime::currentDateTimeUtc();
        NoteEntry entry;
        entry.id = QStringLiteral("e1");
        entry.text = QStringLiteral("Saved words");
        entry.createdAt = old.createdAt;
        old.entries = {entry};
        const QString saved = QStringLiteral(".gitease/notes/ada/old.json");
        m_repo->writeFile(saved, serializeNoteFile(old));
        m_repo->commitAll(QStringLiteral("Older note"));
        const QByteArray savedContent = m_repo->readFile(saved);

        m_repo->writeFile(QStringLiteral("story.txt"), "changed\n");
        refresh();
        runOk(m_service->holdFileNote(QStringLiteral("story.txt"), QStringLiteral("Waiting words")));
        const RepositoryState &state = *m_service->state();
        QCOMPARE(state.pendingNotes().size(), 1);

        m_repo->writeFile(saved, "{ \"broken\": true }");
        m_repo->writeFile(QStringLiteral(".gitease/notes/someone/made-up.json"), "{}");
        refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_repo->readFile(saved), savedContent, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!m_repo->exists(QStringLiteral(".gitease/notes/someone/made-up.json")), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(state.status().files.size() == 1, 30000);
        QCOMPARE(state.pendingNotes().size(), 1); // waiting notes are on this computer, out of reach of the repair
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("changed\n"));
        QVERIFY(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(contents:subject)"), SafetyPoints::kRefPrefix})
                    .contains("|repair|"));

        QVERIFY(QDir(m_repo->path(QStringLiteral(".gitease"))).removeRecursively());
        refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_repo->readFile(saved), savedContent, 30000);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("changed\n"));
    }

    void settingsChangeWithoutASnapshotAndOldOnesAreHidden()
    {
        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        // Settings an older GitEase saved as a snapshot of their own: still read, and hidden from the timeline.
        m_repo->writeFile(QStringLiteral(".gitease/config.json"), ProjectConfig::withVersionColor({}, QStringLiteral("main"), 2));
        m_repo->commitAll(L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), QStringLiteral("main")}}));
        m_repo->writeFile(QStringLiteral("cover.txt"), "red\n");
        m_repo->commitAll(L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), QStringLiteral("the cover")}}));
        refresh();
        const Timeline before = loadTimeline(false);
        const Snapshot *older = findSnapshot(before, L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), QStringLiteral("main")}}));
        QVERIFY(older);
        QVERIFY(isNoteSnapshot(*older)); // the rail and All versions leave it out
        QVERIFY(!isNoteSnapshot(*findSnapshot(before, QStringLiteral("Story edit"))));
        const Snapshot *cover = findSnapshot(before, L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), QStringLiteral("the cover")}}));
        QVERIFY(cover);
        QVERIFY(!isNoteSnapshot(*cover)); // the same words, but it saved a real file
        const QByteArray head = m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        runOk(m_service->saveVersionColor(QStringLiteral("cover-ideas"), 4));
        runOk(m_service->saveTagLists(std::nullopt, QList<TagDefinition>{}));
        ProjectConfig::ProjectLook look;
        look.name = QStringLiteral("Hikâye");
        runOk(m_service->saveProjectLook(look));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), head);
        QCOMPARE(loadTimeline(false).rows.size(), before.rows.size());

        // The first shared commit started from the older settings, so main keeps its colour.
        QFile config(SharedRecords::settingsFile(m_repo->root(), QStringLiteral("config.json")));
        // Read from the local copy, not the project folder (its full path can be spelt differently: /private/var, short names).
        QVERIFY2(QFileInfo(config.fileName()).absolutePath().endsWith(QLatin1StringView("gitease/shared")), qPrintable(config.fileName()));
        QVERIFY(config.open(QIODevice::ReadOnly));
        const QByteArray json = config.readAll();
        QCOMPARE(ProjectConfig::versionColors(json).value(QStringLiteral("main")), 2);
        QCOMPARE(ProjectConfig::versionColors(json).value(QStringLiteral("cover-ideas")), 4);
        QCOMPARE(ProjectConfig::look(json).name, QStringLiteral("Hikâye"));
        QVERIFY(ProjectConfig::tags(json).has_value());
        QCOMPARE(sharedFiles(QString()), QStringList{QStringLiteral("config.json")});
    }

private:
    /// This person's copy of `version` (docs/03), as GitEase adopted it when the project opened.
    QString copyOf(const QString &version) const
    {
        const QString id = QString::fromUtf8(m_repo->git({QStringLiteral("config"), QStringLiteral("gitease.personalid")})).trimmed();
        return QStringLiteral("gitease/") + id + QLatin1Char('/') + version;
    }

    Timeline loadTimeline(bool allVersions)
    {
        Timeline result;
        const auto outcome = track(m_service->loadTimeline(allVersions, [&](const Timeline &timeline) { result = timeline; }));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return result;
    }

    QList<FileChange> loadFiles(const Snapshot &snapshot)
    {
        QList<FileChange> result;
        const auto outcome = track(m_service->loadSnapshotFiles(snapshot, [&](const QList<FileChange> &files) { result = files; }));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return result;
    }

    FileDiff loadDiff(const Snapshot &snapshot, const FileChange &file)
    {
        FileDiff result;
        const auto outcome = track(m_service->loadSnapshotDiff(snapshot, file, [&](const FileDiff &diff) { result = diff; }));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return result;
    }

    /// The files under `folder` in the shared history of notes, tags and settings, sorted.
    QStringList sharedFiles(const QString &folder) const
    {
        QStringList arguments{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("--name-only"), QString(SharedRecords::kRef)};
        if (!folder.isEmpty())
            arguments << QStringLiteral("--") << folder;
        QStringList files = QString::fromUtf8(m_repo->git(arguments)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        files.sort();
        return files;
    }

    void refresh()
    {
        const auto outcome = track(m_service->refreshStatus());
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
    }

    static int rowOf(const Timeline &timeline, const QString &subject)
    {
        for (int i = 0; i < timeline.rows.size(); ++i) {
            if (timeline.rows[i].snapshot.subject == subject)
                return i;
        }
        return -1;
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<TempRepo> m_repo;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestHistory)
#include "tst_history.moc"
