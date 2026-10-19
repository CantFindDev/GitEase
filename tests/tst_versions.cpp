#include "core/model/BringBack.h"
#include "core/model/VersionNames.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::Outcome;
using gitease::test::TempRepo;
using gitease::test::track;

class TestVersions : public QObject {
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

    void init()
    {
        m_repo = std::make_unique<TempRepo>(QStringLiteral("sürüm projesi"));
        QVERIFY(m_repo->isValid());
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nline two\nline three\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1original", 14));
        m_repo->commitAll(QStringLiteral("First snapshot"));
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(m_service->openRepository(m_repo->root()));
    }

    void cleanup()
    {
        m_service.reset();
        m_repo.reset();
    }

    // ---- Pure helpers ----

    void versionNamesFromUserText_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("expected");
        QTest::newRow("spaces") << QStringLiteral("Cover ideas") << QStringLiteral("Cover-ideas");
        QTest::newRow("turkish") << QStringLiteral("kapak fikirleri ğüş") << QStringLiteral("kapak-fikirleri-ğüş");
        QTest::newRow("forbidden characters") << QStringLiteral("what? *really*: [v2]~^") << QStringLiteral("what-really-v2]");
        QTest::newRow("dots and slashes") << QStringLiteral("../art//v1..2.lock") << QStringLiteral("art/v1.2");
        QTest::newRow("only punctuation") << QStringLiteral(" -./ ") << QString();
        QTest::newRow("reserved") << QStringLiteral("HEAD") << QString();
    }

    void versionNamesFromUserText()
    {
        QFETCH(QString, typed);
        QFETCH(QString, expected);
        QCOMPARE(VersionNames::fromUserText(typed), expected);
    }

    void versionNameSuggestion()
    {
        QCOMPARE(VersionNames::suggestionFromSubject(QStringLiteral("Opening paragraph!")), QStringLiteral("from-opening-paragraph"));
        QCOMPARE(VersionNames::suggestionFromSubject(QStringLiteral("???")), QStringLiteral("new-version"));
    }

    void keptEntriesParsing()
    {
        const QByteArray a(40, 'a');
        const QByteArray b(40, 'b');
        const QByteArray c(40, 'c');
        QByteArray output = "refs/gitease/aside/20260917-1-switch" + QByteArray(1, '\0') + a + '\0' + "1758100000" + '\0'
                            + b + ' ' + c + '\0' + "On main: GitEase|put-aside|switch|main\n";
        output += "refs/gitease/backup/20260916-1-discard" + QByteArray(1, '\0') + b + '\0' + "1758000000" + '\0'
                  + a + ' ' + c + '\0' + "GitEase|backup|discard|kapak-fikirleri\n";
        output += "refs/gitease/backup/old" + QByteArray(1, '\0') + c + '\0' + "1757000000" + '\0' + a + '\0'
                  + "GitEase safety backup\n";
        const QList<PutAsideEntry> entries = SafetyPoints::parseEntries(output);
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries[0].kind, PutAsideEntry::Kind::PutAside);
        QCOMPARE(entries[0].reason, QStringLiteral("switch"));
        QCOMPARE(entries[0].versionName, QStringLiteral("main"));
        QCOMPARE(entries[0].baseId, QString::fromLatin1(b));
        QCOMPARE(entries[1].kind, PutAsideEntry::Kind::Backup);
        QCOMPARE(entries[1].versionName, QStringLiteral("kapak-fikirleri"));
        QVERIFY(!entries[2].canBringBack()); // older backups had a single parent
    }

    // ---- Put aside & bring back ----

    void filesChangedRightAfterPuttingAsideJoinTheSameEntry()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmy unsaved edit\nline three\n");
        m_repo->writeFile(QStringLiteral("notlar.txt"), "my note\n");
        refresh();

        const QString root = m_repo->root();
        ScriptedGitOperation operation(QStringLiteral("test"), GitExecutable{TempRepo::gitPath(), m_platform.get()});
        auto kept = std::make_shared<QString>();
        SafetyPoints::addPutAsideSteps(operation, root, QStringLiteral("switch"), QStringLiteral("main"), kept);
        // A program writes into the folder right after: one file it changes, one it makes.
        operation.addAction([this](ScriptedGitOperation &) {
            m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1program", 13));
            m_repo->writeFile(QStringLiteral("önbellek.txt"), "made by a program\n");
        });
        SafetyPoints::addPutAsideAgainSteps(operation, root, QStringLiteral("switch"), QStringLiteral("main"), kept);
        const auto outcome = track(&operation);
        operation.start();
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));

        refresh();
        QVERIFY(!state().hasUnsavedChanges());
        QCOMPARE(m_service->state()->putAside().size(), 1);
        QCOMPARE(m_service->state()->putAside().first().ref, *kept);

        // Bringing it back gives the folder exactly as it was before the switch.
        runOk(m_service->bringBack(m_service->state()->putAside().first(), {}, {}));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmy unsaved edit\nline three\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("notlar.txt")), QByteArray("my note\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1program", 13));
        QCOMPARE(m_repo->readFile(QStringLiteral("önbellek.txt")), QByteArray("made by a program\n"));
    }

    void openingGivesBackWorkAStoppedSyncLeftAside()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmy unsaved edit\nline three\n");
        refresh();
        // As if GitEase quit right after a sync had put the work aside.
        ScriptedGitOperation operation(QStringLiteral("test"), GitExecutable{TempRepo::gitPath(), m_platform.get()});
        SafetyPoints::addPutAsideSteps(operation, m_repo->root(), QStringLiteral("sync"), QStringLiteral("main"));
        const auto outcome = track(&operation);
        operation.start();
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY(outcome->succeeded());
        m_repo->git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("gitease.syncpending"), QStringLiteral("main")});
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nline two\nline three\n"));

        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(m_service->openRepository(m_repo->root()));

        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmy unsaved edit\nline three\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
        QVERIFY(state().syncVersion.isEmpty());
    }

    void putAsideAndBringBack()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmy unsaved edit\nline three\n");
        m_repo->writeFile(QStringLiteral("yeni klasör/fikir ğ.txt"), "new idea\n");
        refresh();

        QString ref;
        runOk(m_service->putAside([&](const QString &created) { ref = created; }));
        QVERIFY(ref.startsWith(SafetyPoints::kAsidePrefix));
        QVERIFY(!state().hasUnsavedChanges());
        QVERIFY(!m_repo->exists(QStringLiteral("yeni klasör/fikir ğ.txt")));
        QCOMPARE(m_service->state()->putAside().size(), 1);
        const PutAsideEntry entry = m_service->state()->putAside().first();
        QCOMPARE(entry.kind, PutAsideEntry::Kind::PutAside);
        QCOMPARE(entry.versionName, QStringLiteral("main"));
        QVERIFY(m_repo->git({QStringLiteral("stash"), QStringLiteral("list")}).isEmpty()); // the user's stash list stays clean

        // Looking inside shows both the edit and the new file.
        QList<FileChange> files;
        runOk(m_service->loadPutAsideFiles(entry, [&](const QList<FileChange> &result) { files = result; }));
        QCOMPARE(files.size(), 2);
        FileDiff newFileDiff;
        const auto newFile = std::find_if(files.cbegin(), files.cend(), [](const FileChange &f) { return f.path.startsWith(QStringLiteral("yeni")); });
        QVERIFY(newFile != files.cend());
        runOk(m_service->loadPutAsideDiff(entry, *newFile, [&](const FileDiff &diff) { newFileDiff = diff; }));
        QCOMPARE(newFileDiff.kind, FileDiff::Kind::Text);
        QCOMPARE(newFileDiff.hunks.first().lines.first().text, QStringLiteral("new idea"));

        runOk(m_service->bringBack(entry));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmy unsaved edit\nline three\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("yeni klasör/fikir ğ.txt")), QByteArray("new idea\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void bringingBackKeepsTheWorkAlreadyThere()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nkept edit\nline three\n");
        refresh();
        runOk(m_service->putAside());
        const PutAsideEntry entry = m_service->state()->putAside().first();

        // Something else is unsaved when the kept work comes back.
        m_repo->writeFile(QStringLiteral("other.txt"), "work in progress\n");
        refresh();
        runOk(m_service->bringBack(entry));

        // Both are in the folder, and no new "unsaved work" row was left behind.
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept edit\nline three\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("other.txt")), QByteArray("work in progress\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());

        // A second click on the same (now gone) entry is refused instead of applying it twice.
        QCOMPARE(runExpectingError(m_service->bringBack(entry)).kind, UserFacingError::Kind::NotAllowed);
        QCOMPARE(runExpectingError(m_service->forgetPutAside(entry)).kind, UserFacingError::Kind::NotAllowed);
    }

    void nothingToPutAside()
    {
        QCOMPARE(runExpectingError(m_service->putAside()).kind, UserFacingError::Kind::NotAllowed);
    }

    void backupsCanBeBroughtBack()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "discarded work\n");
        refresh();
        QString backupRef;
        runOk(m_service->discardChanges(state().files, [&](const QString &ref) { backupRef = ref; }));
        QVERIFY(backupRef.startsWith(SafetyPoints::kRefPrefix));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nline two\nline three\n"));

        const PutAsideEntry backup = m_service->state()->putAside().first();
        QCOMPARE(backup.kind, PutAsideEntry::Kind::Backup);
        QVERIFY(backup.canBringBack());
        runOk(m_service->bringBack(backup));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("discarded work\n"));
    }

    // ---- Versions ----

    void createRenameAndDeleteVersions()
    {
        runOk(m_service->createVersion(QStringLiteral("Kapak fikirleri")));
        QCOMPARE(state().versionName, QStringLiteral("Kapak-fikirleri"));
        QCOMPARE(runExpectingError(m_service->createVersion(QStringLiteral("Kapak fikirleri"))).kind, UserFacingError::Kind::NotAllowed);

        runOk(m_service->renameVersion(QStringLiteral("Kapak-fikirleri"), QStringLiteral("cover ideas")));
        QCOMPARE(state().versionName, QStringLiteral("cover-ideas"));

        // Can't delete the version in use, nor one with snapshots of its own.
        QCOMPARE(runExpectingError(m_service->deleteVersion(QStringLiteral("cover-ideas"))).kind, UserFacingError::Kind::NotAllowed);
        m_repo->writeFile(QStringLiteral("cover.txt"), "orange\n");
        m_repo->commitAll(QStringLiteral("Orange cover"));
        runOk(m_service->switchVersion(QStringLiteral("main")));
        QCOMPARE(runExpectingError(m_service->deleteVersion(QStringLiteral("cover-ideas"))).kind, UserFacingError::Kind::NotAllowed);

        runOk(m_service->bringInVersion(QStringLiteral("cover-ideas")));
        runOk(m_service->deleteVersion(QStringLiteral("cover-ideas")));
        QList<VersionInfo> versions;
        runOk(m_service->loadVersions([&](const QList<VersionInfo> &result) { versions = result; }));
        QCOMPARE(versions.size(), 1);
        QVERIFY(versions.first().isCurrent);
    }

    void eachVersionKeepsItsUnsavedWork()
    {
        m_repo->git({QStringLiteral("branch"), QStringLiteral("other")});
        m_repo->writeFile(QStringLiteral("story.txt"), "main's unsaved work\n");
        refresh();

        runOk(m_service->switchVersion(QStringLiteral("other")));
        QCOMPARE(state().versionName, QStringLiteral("other"));
        QVERIFY(!state().hasUnsavedChanges());
        m_repo->writeFile(QStringLiteral("notes.txt"), "other's unsaved work\n");
        refresh();

        runOk(m_service->switchVersion(QStringLiteral("main")));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("main's unsaved work\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("notes.txt")));

        runOk(m_service->switchVersion(QStringLiteral("other")));
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("other's unsaved work\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nline two\nline three\n"));
        // main's work is waiting for main; nothing was lost.
        QCOMPARE(m_service->state()->putAside().size(), 1);
        QCOMPARE(m_service->state()->putAside().first().versionName, QStringLiteral("main"));
    }

    // ---- Visiting old snapshots ----

    void visitOldSnapshotAndReturn()
    {
        const QString first = head();
        m_repo->writeFile(QStringLiteral("story.txt"), "second version\n");
        m_repo->commitAll(QStringLiteral("Second snapshot"));
        m_repo->writeFile(QStringLiteral("story.txt"), "unsaved on top of second\n");
        refresh();

        runOk(m_service->visitSnapshot(snapshot(first)));
        QVERIFY(state().isVisiting());
        QCOMPARE(state().visitReturnVersion, QStringLiteral("main"));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nline two\nline three\n"));

        QCOMPARE(runExpectingError(m_service->saveSnapshot(QStringLiteral("x"), {})).kind, UserFacingError::Kind::NeedsNewVersion);

        runOk(m_service->returnToLatest());
        QVERIFY(!state().isVisiting());
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QVERIFY(state().visitReturnVersion.isEmpty());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("unsaved on top of second\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void keepWorkingFromAnOldSnapshot()
    {
        const QString first = head();
        m_repo->writeFile(QStringLiteral("story.txt"), "second version\n");
        m_repo->commitAll(QStringLiteral("Second snapshot"));

        runOk(m_service->visitSnapshot(snapshot(first)));
        m_repo->writeFile(QStringLiteral("story.txt"), "a different direction\n");
        refresh();
        runOk(m_service->createVersion(QStringLiteral("different direction")));

        QCOMPARE(state().versionName, QStringLiteral("different-direction"));
        QVERIFY(!state().isVisiting());
        QVERIFY(state().visitReturnVersion.isEmpty());
        QCOMPARE(head(), first);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("a different direction\n")); // edits came along
    }

    // ---- Bringing versions in ----

    void bringInMovesAheadWithoutExtraSnapshot()
    {
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("feature")});
        m_repo->writeFile(QStringLiteral("feature.txt"), "new feature\n");
        m_repo->commitAll(QStringLiteral("Feature work"));
        const QString featureTip = head();
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        refresh();

        BringInPreview preview;
        runOk(m_service->previewBringIn(QStringLiteral("feature"), [&](const BringInPreview &result) { preview = result; }));
        QVERIFY(preview.fastForward);
        QVERIFY(!preview.alreadyIncluded);
        QCOMPARE(preview.snapshots.size(), 1);
        QCOMPARE(preview.files.size(), 1);

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QCOMPARE(head(), featureTip);
        QVERIFY(m_repo->git({QStringLiteral("log"), QStringLiteral("--merges"), QStringLiteral("--oneline")}).isEmpty());
    }

    void bringInPutsSnapshotsNobodyHasOnTop()
    {
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("feature")});
        m_repo->writeFile(QStringLiteral("feature.txt"), "new feature\n");
        m_repo->commitAll(QStringLiteral("Feature work"));
        const QString featureTip = head();
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        m_repo->writeFile(QStringLiteral("main.txt"), "main work\n");
        m_repo->commitAll(QStringLiteral("Main work"));
        const QString before = head();
        m_repo->writeFile(QStringLiteral("story.txt"), "unsaved while bringing in\n");
        refresh();

        BringInPreview preview;
        runOk(m_service->previewBringIn(QStringLiteral("feature"), [&](const BringInPreview &result) { preview = result; }));
        QCOMPARE(preview.way, BringInWay::PutOnTop);

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().bringInVersion.isEmpty());
        QCOMPARE(lastTitle(), QStringLiteral("Main work"));
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")})).trimmed(), featureTip);
        QVERIFY(m_repo->git({QStringLiteral("log"), QStringLiteral("--merges"), QStringLiteral("--oneline")}).isEmpty());
        QVERIFY(m_repo->exists(QStringLiteral("feature.txt")));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("unsaved while bringing in\n"));
        // What was there before is kept, just in case.
        QVERIFY(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-bring-in/")})
                    .contains(before.toUtf8()));
    }

    void bringInJoinsWhenYourSnapshotsAreUploaded()
    {
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("feature")});
        m_repo->writeFile(QStringLiteral("feature.txt"), "new feature\n");
        m_repo->commitAll(QStringLiteral("Feature work"));
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        m_repo->writeFile(QStringLiteral("main.txt"), "main work\n");
        m_repo->commitAll(QStringLiteral("Main work"));
        markUploaded();
        m_repo->writeFile(QStringLiteral("story.txt"), "unsaved while bringing in\n");
        refresh();

        BringInPreview preview;
        runOk(m_service->previewBringIn(QStringLiteral("feature"), [&](const BringInPreview &result) { preview = result; }));
        QCOMPARE(preview.way, BringInWay::Join);

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(!state().needsDecisions());
        QCOMPARE(lastTitle(), QStringLiteral("Brought in feature"));
        QVERIFY(m_repo->exists(QStringLiteral("feature.txt")));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("unsaved while bringing in\n"));
    }

    void bringInJoinsWhenAnotherVersionHasYourSnapshots()
    {
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("feature")});
        m_repo->writeFile(QStringLiteral("feature.txt"), "new feature\n");
        m_repo->commitAll(QStringLiteral("Feature work"));
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        m_repo->writeFile(QStringLiteral("main.txt"), "main work\n");
        m_repo->commitAll(QStringLiteral("Main work"));
        m_repo->git({QStringLiteral("branch"), QStringLiteral("ideas")}); // "ideas" starts from Main work
        refresh();

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QCOMPARE(lastTitle(), QStringLiteral("Brought in feature"));
    }

    void lineUpWithoutAServer()
    {
        for (const QString &version : {QStringLiteral("art"), QStringLiteral("dev")}) {
            m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), version, copyOf(QStringLiteral("main"))});
            m_repo->writeFile(version + QStringLiteral(".txt"), "x\n");
            m_repo->commitAll(QStringLiteral("Work on ") + version);
        }
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        refresh();

        QCOMPARE(runExpectingError(m_service->lineUpVersions({QStringLiteral("main")}, true)).kind, UserFacingError::Kind::NotAllowed);
        runOk(m_service->lineUpVersions({QStringLiteral("art"), QStringLiteral("dev")}, true));
        QVERIFY(!state().needsDecisions());
        // Versions made with another tool became this person's copies on the way.
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("rev-parse"), copyOf(QStringLiteral("art"))})).trimmed(), head());
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("rev-parse"), copyOf(QStringLiteral("dev"))})).trimmed(), head());
        QVERIFY(m_repo->exists(QStringLiteral("art.txt")));
        QVERIFY(m_repo->exists(QStringLiteral("dev.txt")));
    }

    void bringInWayRules()
    {
        QCOMPARE(core::chooseBringInWay(3, 0, 0, 0), BringInWay::MoveAhead);
        QCOMPARE(core::chooseBringInWay(0, 2, 2, 0), BringInWay::MoveAhead); // nothing new comes in
        QCOMPARE(core::chooseBringInWay(3, 2, 2, 0), BringInWay::PutOnTop);
        QCOMPARE(core::chooseBringInWay(3, 2, 1, 0), BringInWay::Join);      // one of them is uploaded
        QCOMPARE(core::chooseBringInWay(3, 2, 2, 1), BringInWay::Join);      // one of them joined versions
    }

    void decidingWhilePuttingSnapshotsOnTop()
    {
        makeConflictingVersions();
        m_repo->writeFile(QStringLiteral("notes.txt"), "unsaved note\n");
        refresh();
        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(state().replaying);
        QVERIFY(state().hasConflicts());
        QCOMPARE(state().bringInVersion, QStringLiteral("feature"));
        QCOMPARE(state().versionName, QStringLiteral("main"));

        // "Yours" is still your own edit while it is put on top.
        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Mine));
        runOk(m_service->resolveConflict(QStringLiteral("art/cover.psd"), ConflictChoice::Theirs));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmain's line two\nline three\n"));
        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(!state().replaying);
        QVERIFY(state().bringInVersion.isEmpty());
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QCOMPARE(lastTitle(), QStringLiteral("Main edits"));
        QVERIFY(m_repo->git({QStringLiteral("log"), QStringLiteral("--merges"), QStringLiteral("--oneline")}).isEmpty());
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1feature", 13));
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("unsaved note\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void cancelPuttingSnapshotsOnTop()
    {
        makeConflictingVersions();
        m_repo->writeFile(QStringLiteral("notes.txt"), "unsaved note\n");
        refresh();
        const QString before = head();

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(state().replaying);
        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().bringInVersion.isEmpty());
        QCOMPARE(head(), before);
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("unsaved note\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void decidingAboutFilesBothSidesChanged()
    {
        makeConflictingVersions();
        markUploaded();
        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(state().merging);
        QVERIFY(state().hasConflicts());
        QCOMPARE(state().bringInVersion, QStringLiteral("feature"));

        // Blocked while deciding.
        QCOMPARE(runExpectingError(m_service->finishDecisions()).kind, UserFacingError::Kind::NotAllowed);
        QCOMPARE(runExpectingError(m_service->switchVersion(QStringLiteral("feature"))).kind, UserFacingError::Kind::NotAllowed);

        // A preview of a clashing text file compares yours with theirs.
        const auto storyChange = std::find_if(state().files.cbegin(), state().files.cend(),
                                              [](const FileChange &f) { return f.path == QLatin1StringView("story.txt"); });
        QVERIFY(storyChange != state().files.cend());
        FileDiff preview;
        runOk(m_service->loadDiff(*storyChange, [&](const FileDiff &diff) { preview = diff; }));
        QCOMPARE(preview.kind, FileDiff::Kind::Text);
        QCOMPARE(preview.beforeLabel, QStringLiteral("Yours"));

        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Both));
        runOk(m_service->resolveConflict(QStringLiteral("art/cover.psd"), ConflictChoice::Theirs));
        QVERIFY(!state().hasConflicts());
        const QByteArray story = m_repo->readFile(QStringLiteral("story.txt"));
        QVERIFY(story.contains("main's line two"));
        QVERIFY(story.contains("feature's line two"));
        QVERIFY(!story.contains("<<<<<<<"));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1feature", 13));

        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().bringInVersion.isEmpty());
        QCOMPARE(m_repo->git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("1"));
    }

    void keepMineAndEditedByHand()
    {
        makeConflictingVersions();
        markUploaded();
        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        runOk(m_service->resolveConflict(QStringLiteral("art/cover.psd"), ConflictChoice::Mine));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1main", 10));

        // Still has markers: refused. Fixed by hand: accepted.
        QCOMPARE(runExpectingError(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::EditedByHand)).kind,
                 UserFacingError::Kind::NotAllowed);
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nhand-merged line two\nline three\n");
        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::EditedByHand));
        runOk(m_service->finishDecisions());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nhand-merged line two\nline three\n"));
    }

    void cancelBringingIn()
    {
        makeConflictingVersions();
        markUploaded();
        m_repo->writeFile(QStringLiteral("notes.txt"), "unsaved note\n");
        refresh();
        const QString before = head();

        runOk(m_service->bringInVersion(QStringLiteral("feature")));
        QVERIFY(state().merging);
        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QCOMPARE(head(), before);
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("unsaved note\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void bringingBackOntoChangedFilesAsksForDecisions()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nkept line two\nline three\n");
        refresh();
        runOk(m_service->putAside());
        const PutAsideEntry entry = m_service->state()->putAside().first();
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nsaved line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Saved something else"));
        refresh();

        runOk(m_service->bringBack(entry));
        QVERIFY(state().hasConflicts());
        QCOMPARE(state().pendingBringBack, entry.ref);

        // Cancel: back to the saved snapshot, and the kept work is still there to try again.
        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nsaved line two\nline three\n"));
        QVERIFY(std::any_of(m_service->state()->putAside().cbegin(), m_service->state()->putAside().cend(),
                            [&](const PutAsideEntry &e) { return e.ref == entry.ref; }));

        // Try again and keep the kept work's line this time.
        runOk(m_service->bringBack(entry));
        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Theirs));
        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept line two\nline three\n"));
        QVERIFY(std::none_of(m_service->state()->putAside().cbegin(), m_service->state()->putAside().cend(),
                             [&](const PutAsideEntry &e) { return e.ref == entry.ref; }));
    }


    // ---- Bringing back never puts anything new aside ----

    void planSplitsFilesByChoice()
    {
        const QList<FileChange> files{{QStringLiteral("a.txt"), {}, ChangeKind::Modified},
                                      {QStringLiteral("b.txt"), {}, ChangeKind::Modified},
                                      {QStringLiteral("gone.txt"), {}, ChangeKind::Deleted},
                                      {QStringLiteral("new name.txt"), QStringLiteral("old name.txt"), ChangeKind::Renamed}};
        const QSet<QString> unsaved{QStringLiteral("b.txt"), QStringLiteral("gone.txt"), QStringLiteral("old name.txt")};
        QCOMPARE(clashingFiles(files, unsaved),
                 (QStringList{QStringLiteral("b.txt"), QStringLiteral("gone.txt"), QStringLiteral("new name.txt")}));

        BringBackPlan plan = planBringBack(files, unsaved, {});
        QCOMPARE(plan.apply, QStringList{QStringLiteral("a.txt")});
        QCOMPARE(plan.undecided.size(), 3);

        BringBackRequest request;
        request.choices.insert(QStringLiteral("b.txt"), ClashChoice::UseKept);
        request.choices.insert(QStringLiteral("gone.txt"), ClashChoice::KeepBoth);
        request.choices.insert(QStringLiteral("new name.txt"), ClashChoice::KeepMine);
        plan = planBringBack(files, unsaved, request);
        QCOMPARE(plan.apply, (QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
        QCOMPARE(plan.overwrite, QStringList{QStringLiteral("b.txt")});
        QCOMPARE(plan.stay, (QStringList{QStringLiteral("gone.txt"), QStringLiteral("new name.txt")}));
        QVERIFY(plan.undecided.isEmpty());

        request = {{QStringLiteral("a.txt")}, {}};
        plan = planBringBack(files, unsaved, request);
        QCOMPARE(plan.apply, QStringList{QStringLiteral("a.txt")});
        QCOMPARE(plan.stay.size(), 3);
        QVERIFY(plan.undecided.isEmpty());

        const QSet<QString> taken{QStringLiteral("art/cover (put aside copy).psd")};
        QCOMPARE(sideCopyPath(QStringLiteral("art/cover.psd"), QStringLiteral("put aside copy"),
                              [&](const QString &path) { return taken.contains(path); }),
                 QStringLiteral("art/cover (put aside copy 2).psd"));
    }

    void bringingBackOntoACleanFolderRemovesExactlyThatEntry()
    {
        const PutAsideEntry older = keepAside(QStringLiteral("story.txt"), "line one\nolder kept\nline three\n");
        const PutAsideEntry newer = keepAside(QStringLiteral("notes.txt"), "newer kept\n");
        QCOMPARE(asideCount(), 2);

        runOk(m_service->bringBack(older));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(m_service->state()->putAside().first().ref, newer.ref);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nolder kept\nline three\n"));
    }

    void bringingBackWithUnrelatedUnsavedWorkLeavesItAlone()
    {
        const PutAsideEntry entry = keepAside(QStringLiteral("story.txt"), "line one\nkept\nline three\n");
        m_repo->writeFile(QStringLiteral("draft.txt"), "still writing\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1repainted", 15));
        refresh();

        runOk(m_service->bringBack(entry));
        QCOMPARE(asideCount(), 0);
        QVERIFY(backupCount() == 0);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept\nline three\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("draft.txt")), QByteArray("still writing\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1repainted", 15));
    }

    void aClashIsRefusedUntilDecidedAndNothingMoves()
    {
        const PutAsideEntry entry = keepAside(QStringLiteral("story.txt"), "line one\nkept\nline three\n");
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmine\nline three\n");
        refresh();

        QStringList clashes;
        runOk(m_service->checkBringBack(entry, [&](const QList<FileChange> &, const QStringList &found) { clashes = found; }));
        QCOMPARE(clashes, QStringList{QStringLiteral("story.txt")});

        // The loop this replaces: every attempt used to add a new entry. Now it adds nothing.
        for (int attempt = 0; attempt < 3; ++attempt) {
            QCOMPARE(runExpectingError(m_service->bringBack(entry)).kind, UserFacingError::Kind::NotAllowed);
            QCOMPARE(asideCount(), 1);
            QCOMPARE(backupCount(), 0);
        }
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmine\nline three\n"));
    }

    void keepMineLeavesThatFileInTheEntry()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nkept\nline three\n");
        m_repo->writeFile(QStringLiteral("idea.txt"), "kept idea\n");
        refresh();
        runOk(m_service->putAside());
        const PutAsideEntry entry = m_service->state()->putAside().first();
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmine\nline three\n");
        refresh();

        runOk(m_service->bringBack(entry, {{}, {{QStringLiteral("story.txt"), ClashChoice::KeepMine}}}));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(m_repo->readFile(QStringLiteral("idea.txt")), QByteArray("kept idea\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmine\nline three\n"));

        const PutAsideEntry rest = m_service->state()->putAside().first();
        QCOMPARE(rest.ref, entry.ref);
        QCOMPARE(rest.when, entry.when);
        QCOMPARE(filesOf(rest), QStringList{QStringLiteral("story.txt")});
    }

    void useKeptSavesMineAsASafetyCopyFirst()
    {
        const PutAsideEntry entry = keepAside(QStringLiteral("story.txt"), "line one\nkept\nline three\n");
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmine\nline three\n");
        refresh();

        runOk(m_service->bringBack(entry, {{}, {{QStringLiteral("story.txt"), ClashChoice::UseKept}}}));
        QCOMPARE(asideCount(), 0);
        QCOMPARE(backupCount(), 1);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept\nline three\n"));
        const PutAsideEntry backup = m_service->state()->putAside().first();
        QCOMPARE(m_repo->git({QStringLiteral("show"), backup.id + QStringLiteral(":story.txt")}),
                 QByteArray("line one\nmine\nline three\n"));
    }

    void keepBothWritesTheKeptVersionBesideMine()
    {
        const PutAsideEntry entry = keepAside(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1kept", 10));
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1mine", 10));
        refresh();

        runOk(m_service->bringBack(entry, {{}, {{QStringLiteral("art/cover.psd"), ClashChoice::KeepBoth}}}));
        QCOMPARE(asideCount(), 0);
        QCOMPARE(backupCount(), 0);
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1mine", 10));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover (put aside copy).psd")), QByteArray("8BPS\0\1kept", 10));
    }

    void cancellingDecisionsKeepsUnsavedWork()
    {
        const PutAsideEntry entry = keepAside(QStringLiteral("story.txt"), "line one\nkept line two\nline three\n");
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nsaved line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Saved something else"));
        m_repo->writeFile(QStringLiteral("draft.txt"), "still writing\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1repainted", 15));
        refresh();

        runOk(m_service->bringBack(entry));
        QVERIFY(state().hasConflicts());
        QCOMPARE(asideCount(), 1);

        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nsaved line two\nline three\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("draft.txt")), QByteArray("still writing\n"));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1repainted", 15));
        QCOMPARE(asideCount(), 1);
        QVERIFY(std::any_of(m_service->state()->putAside().cbegin(), m_service->state()->putAside().cend(),
                            [&](const PutAsideEntry &e) { return e.ref == entry.ref && e.id == entry.id; }));
    }

    void finishingAPartialBringBackKeepsTheRest()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nkept line two\nline three\n");
        m_repo->writeFile(QStringLiteral("idea.txt"), "kept idea\n");
        refresh();
        runOk(m_service->putAside());
        const PutAsideEntry entry = m_service->state()->putAside().first();
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nsaved line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Saved something else"));
        refresh();

        runOk(m_service->bringBack(entry, {{QStringLiteral("story.txt")}, {}}));
        QVERIFY(state().hasConflicts());
        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Theirs));
        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept line two\nline three\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("idea.txt")));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(filesOf(m_service->state()->putAside().first()), QStringList{QStringLiteral("idea.txt")});
    }


    // ---- Bringing back only chosen files ----

    void bringingBackOneFileLeavesTheRestInTheEntry()
    {
        const PutAsideEntry entry = keepThreeFilesAside();
        BringBackResult result;
        runOk(m_service->bringBack(entry, {{QStringLiteral("story.txt")}, {}}, [&](const BringBackResult &done) { result = done; }));

        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept\nline three\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("yeni klasör/fikir.txt")));
        QVERIFY(m_repo->exists(QStringLiteral("art/cover.psd")));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(result.broughtBack, QStringList{QStringLiteral("story.txt")});
        QCOMPARE(result.left, 2);
        QCOMPARE(filesOf(m_service->state()->putAside().first()),
                 (QStringList{QStringLiteral("art/kapak.psd"), QStringLiteral("yeni klasör/fikir.txt")}));
    }

    void bringingBackTheRestStepByStepEmptiesTheEntry()
    {
        keepThreeFilesAside();
        const auto current = [this] { return m_service->state()->putAside().first(); };

        // A new file and a renamed one: the rename's old and new names travel together.
        runOk(m_service->bringBack(current(), {{QStringLiteral("yeni klasör/fikir.txt"), QStringLiteral("art/kapak.psd")}, {}}));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(m_repo->readFile(QStringLiteral("yeni klasör/fikir.txt")), QByteArray("new idea\n"));
        QVERIFY(m_repo->exists(QStringLiteral("art/kapak.psd")));
        QVERIFY(!m_repo->exists(QStringLiteral("art/cover.psd")));
        QCOMPARE(filesOf(current()), QStringList{QStringLiteral("story.txt")});

        runOk(m_service->bringBack(current(), {{QStringLiteral("story.txt")}, {}}));
        QCOMPARE(asideCount(), 0);
        QCOMPARE(backupCount(), 0);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nkept\nline three\n"));
    }

    void undoPutsTheFilesBackIntoTheEntry()
    {
        const PutAsideEntry entry = keepThreeFilesAside();
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmine\nline three\n");
        refresh();
        BringBackResult result;
        runOk(m_service->bringBack(entry, {{}, {{QStringLiteral("story.txt"), ClashChoice::UseKept}}},
                                   [&](const BringBackResult &done) { result = done; }));
        QCOMPARE(asideCount(), 0);
        QCOMPARE(backupCount(), 1);

        runOk(m_service->undoBringBack(result));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(backupCount(), 0);
        QCOMPARE(m_service->state()->putAside().first().id, entry.id);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmine\nline three\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("yeni klasör/fikir.txt")));
        QVERIFY(m_repo->exists(QStringLiteral("art/cover.psd")));
        QVERIFY(!m_repo->exists(QStringLiteral("art/kapak.psd")));
        QCOMPARE(state().files.size(), 1);
    }

    void undoIsRefusedOnceABroughtBackFileWasEdited()
    {
        const PutAsideEntry entry = keepThreeFilesAside();
        BringBackResult result;
        runOk(m_service->bringBack(entry, {{QStringLiteral("story.txt")}, {}}, [&](const BringBackResult &done) { result = done; }));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nedited after\nline three\n");
        refresh();

        QCOMPARE(runExpectingError(m_service->undoBringBack(result)).kind, UserFacingError::Kind::NotAllowed);
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nedited after\nline three\n"));
        QCOMPARE(asideCount(), 1);
        QCOMPARE(filesOf(m_service->state()->putAside().first()).size(), 2);
    }

private:
    /// This person's copy of `version` (docs/03), as GitEase adopted it when the project opened.
    QString copyOf(const QString &version) const
    {
        const QString id = QString::fromUtf8(m_repo->git({QStringLiteral("config"), QStringLiteral("gitease.personalid")})).trimmed();
        return QStringLiteral("gitease/") + id + QLatin1Char('/') + version;
    }

    const RepoStatus &state() const { return m_service->state()->status(); }

    int countOf(PutAsideEntry::Kind kind) const
    {
        const QList<PutAsideEntry> &entries = m_service->state()->putAside();
        return int(std::count_if(entries.cbegin(), entries.cend(), [kind](const PutAsideEntry &e) { return e.kind == kind; }));
    }
    int asideCount() const { return countOf(PutAsideEntry::Kind::PutAside); }
    int backupCount() const { return countOf(PutAsideEntry::Kind::Backup); }

    // Changes one file, puts it aside, and returns the new entry.
    PutAsideEntry keepAside(const QString &path, const QByteArray &content)
    {
        m_repo->writeFile(path, content);
        refresh();
        QString ref;
        runOk(m_service->putAside([&](const QString &created) { ref = created; }));
        const QList<PutAsideEntry> &entries = m_service->state()->putAside();
        const auto entry = std::find_if(entries.cbegin(), entries.cend(), [&](const PutAsideEntry &e) { return e.ref == ref; });
        return entry == entries.cend() ? PutAsideEntry{} : *entry;
    }

    // Puts aside an edit, a new file in a Turkish folder name, and a rename; returns the entry.
    PutAsideEntry keepThreeFilesAside()
    {
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nkept\nline three\n");
        m_repo->writeFile(QStringLiteral("yeni klasör/fikir.txt"), "new idea\n");
        m_repo->git({QStringLiteral("mv"), QStringLiteral("art/cover.psd"), QStringLiteral("art/kapak.psd")});
        refresh();
        runOk(m_service->putAside());
        m_repo->git({QStringLiteral("reset"), QStringLiteral("-q")});
        refresh();
        return m_service->state()->putAside().first();
    }

    QStringList filesOf(const PutAsideEntry &entry)
    {
        QStringList paths;
        runOk(m_service->loadPutAsideFiles(entry, [&](const QList<FileChange> &files) {
            for (const FileChange &file : files)
                paths.append(file.path);
        }));
        paths.sort();
        return paths;
    }

    QString head() const
    {
        return QString::fromLatin1(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed());
    }

    Snapshot snapshot(const QString &id) const
    {
        Snapshot result;
        result.id = id;
        return result;
    }

    void makeConflictingVersions()
    {
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("feature")});
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nfeature's line two\nline three\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1feature", 13));
        m_repo->commitAll(QStringLiteral("Feature edits"));
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), copyOf(QStringLiteral("main"))});
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmain's line two\nline three\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1main", 10));
        m_repo->commitAll(QStringLiteral("Main edits"));
        refresh();
    }

    void refresh() { runOk(m_service->refreshStatus()); }

    /// As if the current snapshot were uploaded: a bring-in can no longer put it on top.
    void markUploaded()
    {
        m_repo->git({QStringLiteral("update-ref"), QStringLiteral("refs/remotes/origin/main"), QStringLiteral("HEAD")});
        refresh();
    }

    QString lastTitle() const
    {
        return QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed();
    }

    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    UserFacingError runExpectingError(GitOperation *operation)
    {
        const auto outcome = track(operation);
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000); }();
        if (outcome->succeeded())
            QTest::qFail("expected the operation to be refused", __FILE__, __LINE__);
        return outcome->error;
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<TempRepo> m_repo;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestVersions)
#include "tst_versions.moc"
