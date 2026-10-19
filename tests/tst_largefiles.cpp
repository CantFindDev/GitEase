#include "core/errors/ErrorCatalog.h"
#include "core/lfs/BigFiles.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/model/FileLock.h"
#include "core/parsing/LockParser.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

// git-lfs isn't needed for the pure tests, only for the ones that really store a file.
bool lfsInstalled()
{
    QProcess process;
    process.start(TempRepo::gitPath(), {QStringLiteral("lfs"), QStringLiteral("version")});
    return process.waitForFinished(30000) && process.exitStatus() == QProcess::NormalExit
        && process.exitCode() == 0;
}

FileChange changed(const QString &path, const QString &originalPath = {})
{
    FileChange file;
    file.path = path;
    file.originalPath = originalPath;
    file.worktreeCode = 'M';
    return file;
}

FileLock heldBy(const QString &path, const QString &owner, bool mine)
{
    FileLock lock;
    lock.id = QStringLiteral("7");
    lock.path = path;
    lock.owner = owner;
    lock.mine = mine;
    return lock;
}

} // namespace

class TestLargeFiles : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        m_platform = platform::createPlatform();
        m_hasLfs = lfsInstalled();
    }

    void init() { m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()}); }
    void cleanup() { m_service.reset(); }

    // ---- The offered kinds of big file ----

    void presetsAreUsable()
    {
        QSet<QString> ids;
        for (const LargeFileType &type : LargeFileTypes::all()) {
            QVERIFY2(!type.id.isEmpty(), qPrintable(type.name));
            QVERIFY2(!ids.contains(type.id), qPrintable(type.id));
            ids.insert(type.id);
            QVERIFY(!type.name.isEmpty());
            QVERIFY(!type.examples.isEmpty());
            QVERIFY(!type.patterns.isEmpty());
            QCOMPARE(QSet<QString>(type.patterns.cbegin(), type.patterns.cend()).size(), type.patterns.size());
            for (const QString &pattern : type.patterns)
                QVERIFY2(pattern.startsWith(QLatin1Char('*')), qPrintable(pattern));
        }
        QVERIFY(ids.contains(QStringLiteral("design")));
        QVERIFY(ids.contains(QStringLiteral("video")));
        QVERIFY(LargeFileTypes::find(QStringLiteral("unity")) != nullptr);
        QVERIFY(LargeFileTypes::find(QStringLiteral("nothing like this")) == nullptr);
    }

    void aTypedKindBecomesAPattern()
    {
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral(".exr")), QStringLiteral("*.exr"));
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral("  exr ")), QStringLiteral("*.exr"));
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral("*.exr")), QStringLiteral("*.exr"));
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral("scene.blend")), QStringLiteral("scene.blend"));
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral("renders\\final cut\\*.bin")), QStringLiteral("renders/final cut/*.bin"));
        QCOMPARE(LargeFileTypes::patternFor(QStringLiteral("./big/**")), QStringLiteral("big/**"));
        for (const QString &unusable : {QString(), QStringLiteral("   "), QStringLiteral("# note"), QStringLiteral("!*.psd"),
                                        QStringLiteral("*"), QStringLiteral("**"), QStringLiteral("a\"b"), QStringLiteral("[attr]x")})
            QVERIFY2(LargeFileTypes::patternFor(unusable).isEmpty(), qPrintable(unusable));
    }

    void ownKindsAreTheOnesNoPresetHas()
    {
        const QString preset = LargeFileTypes::all().constFirst().patterns.constFirst();
        const QStringList tracked{preset, QStringLiteral("*.capy"), QStringLiteral("renders/*.bin"), QStringLiteral("*.capy")};
        QCOMPARE(LargeFileTypes::ownPatterns(tracked), (QStringList{QStringLiteral("*.capy"), QStringLiteral("renders/*.bin")}));
        QVERIFY(LargeFileTypes::ownPatterns({preset}).isEmpty());

        // Adding and removing one's own kind goes through the same list the presets use.
        const QByteArray added = LargeFileTypes::updated({}, {QStringLiteral("*.capy"), QStringLiteral("renders/final cut/*.bin")});
        QCOMPARE(LargeFileTypes::ownPatterns(LargeFileTypes::trackedPatterns(added)),
                 (QStringList{QStringLiteral("*.capy"), QStringLiteral("renders/final cut/*.bin")}));
        const QByteArray removed = LargeFileTypes::updated(added, {}, {QStringLiteral("*.capy")});
        QCOMPARE(LargeFileTypes::trackedPatterns(removed), QStringList{QStringLiteral("renders/final cut/*.bin")});
    }

    void theMissingGitLfsProblemHasACode()
    {
        // GitService::setLargeFileTypes fails with this entry when git-lfs isn't there.
        const ErrorEntry *entry = ErrorCatalog::find(QStringLiteral("GE-422"));
        QVERIFY(entry);
        QCOMPARE(entry->id, QStringLiteral("err_lfsUnavailableHere"));
        QCOMPARE(entry->topic, QStringLiteral("largeFiles")); // the topic id; the shown name is in en.json
    }

    // ---- Reading .gitattributes ----

    void readsOnlyTheLinesGitLfsHandles()
    {
        const QByteArray attributes =
            "# a comment\n"
            "[attr]binary -diff\n"
            "*.psd filter=lfs diff=lfs merge=lfs -text\n"
            "*.txt text\n"
            "  *.mov   filter=lfs diff=lfs merge=lfs -text  \n"
            "\"my folder/*.tif\" filter=lfs diff=lfs merge=lfs -text\n"
            "*.psd filter=lfs diff=lfs merge=lfs -text\n"
            "*.old -filter\n";
        const QStringList tracked = LargeFileTypes::trackedPatterns(attributes);
        QCOMPARE(tracked, QStringList({QStringLiteral("*.psd"), QStringLiteral("*.mov"),
                                       QStringLiteral("my folder/*.tif")}));
        QVERIFY(LargeFileTypes::trackedPatterns({}).isEmpty());
        QVERIFY(LargeFileTypes::trackedPatterns("*.txt text\n").isEmpty());
    }

    void reportsWhetherATypeIsOnOrPartlyOn()
    {
        const LargeFileType *video = LargeFileTypes::find(QStringLiteral("video"));
        QVERIFY(video);
        QCOMPARE(LargeFileTypes::stateOf(*video, {}), TrackingState::Off);
        QCOMPARE(LargeFileTypes::stateOf(*video, {QStringLiteral("*.mp4")}), TrackingState::Partly);
        QCOMPARE(LargeFileTypes::stateOf(*video, video->patterns), TrackingState::On);

        QVERIFY(LargeFileTypes::summarize({}).isEmpty());
        QCOMPARE(LargeFileTypes::summarize(video->patterns), video->name);
        QVERIFY(LargeFileTypes::summarize({QStringLiteral("*.nothing")}).isEmpty());
    }

    // ---- Writing .gitattributes ----

    void writesTheListWithoutTouchingOtherLines()
    {
        const QByteArray before = "*.txt text\n";
        const QByteArray after = LargeFileTypes::updated(before, {QStringLiteral("*.psd"), QStringLiteral("*.mov")});
        QCOMPARE(after, QByteArray("*.txt text\n"
                                   "\n"
                                   "*.psd filter=lfs diff=lfs merge=lfs -text\n"
                                   "*.mov filter=lfs diff=lfs merge=lfs -text\n"));
        QCOMPARE(LargeFileTypes::trackedPatterns(after),
                 QStringList({QStringLiteral("*.psd"), QStringLiteral("*.mov")}));
    }

    void startsAFileWithAnExplanation()
    {
        const QByteArray written = LargeFileTypes::updated({}, {QStringLiteral("*.psd")});
        QVERIFY(written.startsWith("#"));
        QVERIFY(written.endsWith("*.psd filter=lfs diff=lfs merge=lfs -text\n"));
    }

    void addsNothingTwiceAndKeepsLineEndings()
    {
        const QByteArray windowsStyle = "*.psd filter=lfs diff=lfs merge=lfs -text\r\n";
        const QByteArray after = LargeFileTypes::updated(windowsStyle, {QStringLiteral("*.psd"), QStringLiteral("*.mp4")});
        QCOMPARE(after, QByteArray("*.psd filter=lfs diff=lfs merge=lfs -text\r\n"
                                   "*.mp4 filter=lfs diff=lfs merge=lfs -text\r\n"));
        QCOMPARE(LargeFileTypes::updated(after, {QStringLiteral("*.psd")}), after);
    }

    void takesAKindBackOut()
    {
        const QByteArray before = "*.txt text\n"
                                  "*.psd filter=lfs diff=lfs merge=lfs -text\n"
                                  "*.mov filter=lfs diff=lfs merge=lfs -text\n";
        const QByteArray after = LargeFileTypes::updated(before, {}, {QStringLiteral("*.psd")});
        QCOMPARE(after, QByteArray("*.txt text\n"
                                   "*.mov filter=lfs diff=lfs merge=lfs -text\n"));
        // Taking the last one out leaves no file behind.
        QVERIFY(LargeFileTypes::updated("*.psd filter=lfs diff=lfs merge=lfs -text\n", {},
                                        {QStringLiteral("*.psd")}).isEmpty());
    }

    void quotesPatternsWithSpaces()
    {
        const QByteArray after = LargeFileTypes::updated({}, {QStringLiteral("art work/*.psd")});
        QVERIFY(after.contains("\"art work/*.psd\" filter=lfs"));
        QCOMPARE(LargeFileTypes::trackedPatterns(after), QStringList({QStringLiteral("art work/*.psd")}));
    }

    void matchesFilesTheWayGitDoes()
    {
        const QStringList patterns{QStringLiteral("*.psd"), QStringLiteral("art/*.tif")};
        QVERIFY(LargeFileTypes::matches(QStringLiteral("cover.psd"), patterns));
        QVERIFY(LargeFileTypes::matches(QStringLiteral("deep/folder/cover.PSD"), patterns)); // disks ignore case
        QVERIFY(LargeFileTypes::matches(QStringLiteral("art/scan.tif"), patterns));
        QVERIFY(!LargeFileTypes::matches(QStringLiteral("other/scan.tif"), patterns));
        QVERIFY(!LargeFileTypes::matches(QStringLiteral("notes.txt"), patterns));
        QVERIFY(!LargeFileTypes::matches(QStringLiteral("cover.psd.bak"), patterns));
    }

    // ---- Who reserved what ----

    void readsReservationsFromGitLfs()
    {
        const QByteArray plain = "[{\"id\":\"3\",\"path\":\"art/cover.psd\","
                                 "\"owner\":{\"name\":\"ada\"},\"locked_at\":\"2026-09-17T10:00:00Z\"}]";
        const std::optional<QList<FileLock>> locks = parseLocks(plain);
        QVERIFY(locks.has_value());
        QCOMPARE(locks->size(), 1);
        QCOMPARE(locks->constFirst().id, QStringLiteral("3"));
        QCOMPARE(locks->constFirst().path, QStringLiteral("art/cover.psd"));
        QCOMPARE(locks->constFirst().owner, QStringLiteral("ada"));
        QVERIFY(locks->constFirst().lockedAt.isValid());
        QVERIFY(!locks->constFirst().mine);
    }

    void readsWhichReservationsAreMine()
    {
        const QByteArray verified = "{\"ours\":[{\"id\":1,\"path\":\"mine.psd\",\"owner\":{\"name\":\"me\"}}],"
                                    "\"theirs\":[{\"id\":\"2\",\"path\":\"theirs.psd\",\"owner\":{\"name\":\"ada\"}}]}";
        const std::optional<QList<FileLock>> locks = parseLocks(verified);
        QVERIFY(locks.has_value());
        QCOMPARE(locks->size(), 2);
        QCOMPARE(locks->at(0).path, QStringLiteral("mine.psd"));
        QCOMPARE(locks->at(0).id, QStringLiteral("1")); // a number where a string was expected
        QVERIFY(locks->at(0).mine);
        QVERIFY(!locks->at(1).mine);
    }

    void understandsNothingLockedAndRefusesNonsense()
    {
        QCOMPARE(parseLocks("[]").value().size(), 0);
        QCOMPARE(parseLocks("{\"ours\":[],\"theirs\":[]}").value().size(), 0);
        QCOMPARE(parseLocks("  \n").value().size(), 0);
        QVERIFY(!parseLocks("not json at all").has_value());
        QVERIFY(!parseLocks("[{\"owner\":{\"name\":\"ada\"}}]").has_value()); // no path
        QVERIFY(!parseLocks("{\"ours\":\"nope\"}").has_value());
    }

    void namesTheFilesOtherPeopleHold()
    {
        const QList<FileLock> locks{heldBy(QStringLiteral("theirs.psd"), QStringLiteral("ada"), false),
                                    heldBy(QStringLiteral("mine.psd"), QStringLiteral("me"), true)};
        const QList<FileChange> files{changed(QStringLiteral("mine.psd")), changed(QStringLiteral("theirs.psd")),
                                      changed(QStringLiteral("free.psd"))};
        QCOMPARE(lockedByOthers(files, locks), QStringList({QStringLiteral("theirs.psd")}));
        QVERIFY(lockedByOthers({changed(QStringLiteral("mine.psd"))}, locks).isEmpty());
        // Renaming away from the reserved name doesn't escape the reservation.
        QCOMPARE(lockedByOthers({changed(QStringLiteral("new.psd"), QStringLiteral("theirs.psd"))}, locks),
                 QStringList({QStringLiteral("theirs.psd")}));
        QVERIFY(lockedByOthers(files, {}).isEmpty());
    }

    // ---- Files the online service refuses for being too big ----

    void readsTheFilesGitHubRefused()
    {
        const QString answer = QStringLiteral(
            "remote: error: GH001: Large files detected. You may want to try Git Large File Storage.\n"
            "remote: error: Trace: 7f1c\n"
            "remote: error: See https://gh.io/lfs for more information.\n"
            "remote: error: File art/cover.psd is 182.00 MB; this exceeds GitHub's file size limit of 100.00 MB\n"
            "remote: error: File clips/intro.mov is 1.20 GB; this exceeds GitHub's file size limit of 100.00 MB\n"
            "To https://github.com/someone/project.git\n"
            "! [remote rejected] main -> main (pre-receive hook declined)\n");

        const QList<OversizeFile> files = BigFiles::refusedFiles(answer);
        QCOMPARE(files.size(), 2);
        QCOMPARE(files.at(0).path, QStringLiteral("clips/intro.mov")); // biggest first
        QCOMPARE(files.at(0).bytes, qint64(1.2 * 1024 * 1024 * 1024));
        QCOMPARE(files.at(1).path, QStringLiteral("art/cover.psd"));
        QCOMPARE(files.at(1).bytes, qint64(182) * 1024 * 1024);
        QVERIFY(BigFiles::isTooBig(answer));

        // A file named only once, however often git repeats the message.
        QCOMPARE(BigFiles::refusedFiles(answer + answer).size(), 2);
        // Warnings use the same shape and are read the same way.
        QCOMPARE(BigFiles::refusedFiles(QStringLiteral(
                     "remote: warning: File big.tif is 62.00 MB; this is larger than GitHub's recommended "
                     "maximum file size of 50.00 MB\n")).size(), 1);
    }

    void tellsTheTooBigRefusalFromEveryOtherOne()
    {
        QVERIFY(!BigFiles::isTooBig(QStringLiteral("fatal: Authentication failed for 'https://github.com/x.git/'")));
        QVERIFY(!BigFiles::isTooBig(QStringLiteral("! [rejected] main -> main (fetch first)")));
        QVERIFY(BigFiles::refusedFiles(QStringLiteral("fatal: Authentication failed")).isEmpty());
    }

    void offersTheKindOfFileTheBigOneBelongsTo()
    {
        const BigFileFix fix = BigFiles::fixFor({{QStringLiteral("art/cover.psd"), 182 * 1024 * 1024}}, {});
        const LargeFileType *design = LargeFileTypes::find(QStringLiteral("design"));
        QVERIFY(design);
        QCOMPARE(fix.kinds, QStringList({design->name}));
        QCOMPARE(fix.add, design->patterns);       // nothing is set up yet
        QCOMPARE(fix.convert, design->patterns);
        QVERIFY(!fix.isEmpty());
        QVERIFY(!fix.onlySnapshots());

        // Already set up: only the copies inside the snapshots are left to deal with.
        const BigFileFix known = BigFiles::fixFor({{QStringLiteral("art/cover.psd"), 182 * 1024 * 1024}},
                                                  design->patterns);
        QVERIFY(known.add.isEmpty());
        QCOMPARE(known.convert, design->patterns);
        QVERIFY(known.onlySnapshots());
    }

    void fallsBackToTheFilesEndingWhenNoKindFits()
    {
        const BigFileFix fix = BigFiles::fixFor({{QStringLiteral("data/world.sqlite"), 300 * 1024 * 1024},
                                                 {QStringLiteral("notes/LICENCE"), 200 * 1024 * 1024}}, {});
        QCOMPARE(fix.add, QStringList({QStringLiteral("*.sqlite"), QStringLiteral("LICENCE")}));
        QCOMPARE(fix.convert, fix.add);
        QCOMPARE(fix.kinds.size(), 2);
        QVERIFY(fix.kinds.constFirst().contains(QStringLiteral(".sqlite")));
        QVERIFY(BigFiles::fixFor({}, {}).isEmpty());
    }

    void onlyWarnsAboutFilesThatAreReallyBigAndNotStoredYet()
    {
        const QList<OversizeFile> files = {{QStringLiteral("cover.psd"), 80 * 1024 * 1024},
                                           {QStringLiteral("notes.txt"), 40},
                                           {QStringLiteral("clip.mov"), 700 * 1024 * 1024}};
        const QList<OversizeFile> big = BigFiles::tooBigForSnapshot(files, {});
        QCOMPARE(big.size(), 2);
        QCOMPARE(big.constFirst().path, QStringLiteral("clip.mov")); // biggest first
        // A kind that is already stored separately is nobody's problem.
        QCOMPARE(BigFiles::tooBigForSnapshot(files, {QStringLiteral("*.mov")}).size(), 1);
        QVERIFY(BigFiles::tooBigForSnapshot(files, {QStringLiteral("*.psd"), QStringLiteral("*.mov")}).isEmpty());
    }

    // ---- Through the service, with a real repository ----

    void turnsOnBigFileStorageAndSavesItAsASnapshot()
    {
        if (!m_hasLfs)
            QSKIP("Git LFS isn't installed on this computer");
        TempRepo repo(QStringLiteral("büyük dosyalar"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());

        const LargeFileType *design = LargeFileTypes::find(QStringLiteral("design"));
        QVERIFY(design);
        run(m_service->setLargeFileTypes(design->patterns));

        QVERIFY(repo.exists(QStringLiteral(".gitattributes")));
        const QStringList tracked = LargeFileTypes::trackedPatterns(repo.readFile(QStringLiteral(".gitattributes")));
        QCOMPARE(tracked, design->patterns);
        // Saved as its own snapshot, so everyone gets it; the project folder is clean again.
        QVERIFY(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}))
                    .contains(design->name));
        QVERIFY(m_service->state()->status().files.isEmpty());

        // Doing it again changes nothing and adds no second snapshot.
        const QByteArray before = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        run(m_service->setLargeFileTypes(design->patterns));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), before);
    }

    void savesTheListWrittenAsText()
    {
        TempRepo repo(QStringLiteral("metin"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());

        // A list that stores nothing alongside needs no Git LFS, and is saved as its own snapshot.
        const QByteArray written("# ours\n*.txt text\n");
        run(m_service->saveLargeFileList(written));
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:.gitattributes")}), written);
        QVERIFY(m_service->state()->status().files.isEmpty());

        // The same text again is refused, and nothing is saved.
        const QByteArray before = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});
        const auto same = track(m_service->saveLargeFileList(written));
        QTRY_VERIFY_WITH_TIMEOUT(same->finished, 60000);
        QCOMPARE(same->error.id, QStringLiteral("guard_leftOutListSame"));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), before);

        if (!m_hasLfs)
            return;
        run(m_service->saveLargeFileList("*.exr filter=lfs diff=lfs merge=lfs -text\n"));
        QCOMPARE(LargeFileTypes::trackedPatterns(repo.readFile(QStringLiteral(".gitattributes"))), QStringList{QStringLiteral("*.exr")});
    }

    void theListGoesIntoTheLatestSnapshotWhileItIsOnThisComputerOnly()
    {
        TempRepo repo(QStringLiteral("katlanmış"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("notes.txt"), "two\n");
        repo.commitAll(QStringLiteral("Second chapter"));
        open(repo.root());
        const QByteArray second = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed();

        const QByteArray written("*.txt text\n");
        run(m_service->saveLargeFileList(written));

        QCOMPARE(repo.git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(), QByteArray("2"));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")})).trimmed(),
                 QStringLiteral("Second chapter"));
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:.gitattributes")}), written);
        QCOMPARE(repo.git({QStringLiteral("show"), QStringLiteral("HEAD:notes.txt")}), QByteArray("two\n"));
        QVERIFY(m_service->state()->status().files.isEmpty());
        QVERIFY(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-fold/")})
                    .contains(second));
    }

    void theListMakesItsOwnSnapshotWhenTheLatestIsOnline()
    {
        TempRepo repo(QStringLiteral("çevrimiçi"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("notes.txt"), "two\n");
        repo.commitAll(QStringLiteral("Second chapter"));
        repo.git({QStringLiteral("update-ref"), QStringLiteral("refs/remotes/origin/main"), QStringLiteral("HEAD")});
        open(repo.root());

        run(m_service->saveLargeFileList("*.txt text\n"));

        QCOMPARE(repo.git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(), QByteArray("3"));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}), repo.git({QStringLiteral("rev-parse"), QStringLiteral("origin/main")}));
        QVERIFY(m_service->state()->status().files.isEmpty());
    }

    void storesAMatchingFileOutsideTheHistory()
    {
        if (!m_hasLfs)
            QSKIP("Git LFS isn't installed on this computer");
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());
        run(m_service->setLargeFileTypes({QStringLiteral("*.psd")}));

        repo.writeFile(QStringLiteral("cover.psd"), QByteArray(5000, 'x'));
        run(m_service->refreshStatus());
        const QList<FileChange> files = m_service->state()->status().files;
        QCOMPARE(files.size(), 1);
        run(m_service->saveSnapshot(QStringLiteral("Added the cover"), files));

        // What the snapshot holds is a small pointer, not the file itself.
        const QByteArray stored = repo.git({QStringLiteral("cat-file"), QStringLiteral("-p"),
                                            QStringLiteral("HEAD:cover.psd")});
        QVERIFY2(stored.startsWith("version https://git-lfs.github.com/spec/"), stored.left(60).constData());
        // The file in the folder is still the real thing.
        QCOMPARE(repo.readFile(QStringLiteral("cover.psd")).size(), 5000);
    }

    void movesBigFilesOutOfTheSnapshotsNobodyHasSeenYet()
    {
        if (!m_hasLfs)
            QSKIP("Git LFS isn't installed on this computer");
        TempRepo repo;
        QVERIFY(repo.isValid());
        QTemporaryDir remote;
        QVERIFY(remote.isValid());
        const QString online = QDir::cleanPath(remote.filePath(QStringLiteral("online.git")));
        repo.git({QStringLiteral("init"), QStringLiteral("--bare"), online});

        // One snapshot that is already online, with a big file saved the normal way.
        repo.writeFile(QStringLiteral("early.psd"), QByteArray(4000, 'e'));
        repo.commitAll(QStringLiteral("First"));
        repo.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), online});
        repo.git({QStringLiteral("push"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
        const QByteArray published = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        // ...and one nobody has seen, holding the file the upload would be refused for.
        repo.writeFile(QStringLiteral("cover.psd"), QByteArray(5000, 'x'));
        repo.commitAll(QStringLiteral("Added the cover"));
        open(repo.root());

        // Unsaved work is in the folder too; it must survive the whole thing.
        repo.writeFile(QStringLiteral("notes.txt"), "still here\n");
        run(m_service->refreshStatus());

        const LargeFileType *design = LargeFileTypes::find(QStringLiteral("design"));
        QVERIFY(design);
        run(m_service->storeBigFilesSeparately(design->patterns, {QStringLiteral("*.psd")}));

        // The snapshot nobody had seen now holds a pointer, and the file itself is untouched on disk.
        const QByteArray stored = repo.git({QStringLiteral("cat-file"), QStringLiteral("-p"),
                                            QStringLiteral("HEAD:cover.psd")});
        QVERIFY2(stored.startsWith("version https://git-lfs.github.com/spec/"), stored.left(60).constData());
        QCOMPARE(repo.readFile(QStringLiteral("cover.psd")).size(), 5000);

        // What was already online is exactly as it was: same snapshot, file still stored whole.
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("origin/main")}), published);
        QCOMPARE(repo.git({QStringLiteral("cat-file"), QStringLiteral("-p"),
                           QStringLiteral("origin/main:early.psd")}).size(), 4000);

        // Nothing is lost: what the project looked like before is kept, and so is the unsaved work.
        const QString refs = QString::fromUtf8(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                                                         QStringLiteral("refs/gitease/")}));
        QVERIFY2(refs.contains(QStringLiteral("refs/gitease/before-bigfiles/")), qPrintable(refs));
        QCOMPARE(repo.readFile(QStringLiteral("notes.txt")), QByteArray("still here\n"));
        QVERIFY(LargeFileTypes::trackedPatterns(repo.readFile(QStringLiteral(".gitattributes")))
                    .contains(QStringLiteral("*.psd")));
    }

    void refusesToSetUpBigFilesWhileVisitingAnOldSnapshot()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        const QString first = QString::fromUtf8(
            repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")})).trimmed();
        repo.writeFile(QStringLiteral("notes.txt"), "two\n");
        repo.commitAll(QStringLiteral("Second"));
        open(repo.root());

        Snapshot snapshot;
        snapshot.id = first;
        run(m_service->visitSnapshot(snapshot));
        QVERIFY(m_service->state()->status().isVisiting());

        const auto outcome = track(m_service->setLargeFileTypes({QStringLiteral("*.psd")}));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QCOMPARE(outcome->state, GitOperation::State::Failed);
        QCOMPARE(outcome->error.kind, UserFacingError::Kind::NotAllowed);
        QVERIFY(!repo.exists(QStringLiteral(".gitattributes")));
    }

    void refusesToSaveAFileSomebodyElseReserved()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());

        repo.writeFile(QStringLiteral("cover.psd"), QByteArray(100, 'x'));
        repo.writeFile(QStringLiteral("free.psd"), QByteArray(100, 'y'));
        run(m_service->refreshStatus());
        m_service->state()->setLocks({heldBy(QStringLiteral("cover.psd"), QStringLiteral("ada"), false)});

        const QList<FileChange> files = m_service->state()->status().files;
        QCOMPARE(files.size(), 2);
        const auto refused = track(m_service->saveSnapshot(QStringLiteral("Everything"), files));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 30000);
        QCOMPARE(refused->state, GitOperation::State::Failed);
        QCOMPARE(refused->error.kind, UserFacingError::Kind::NotAllowed);
        QVERIFY2(refused->error.title().contains(QStringLiteral("ada")), qPrintable(refused->error.title()));

        // The rest can still be saved.
        QList<FileChange> rest;
        for (const FileChange &file : files) {
            if (file.path != QStringLiteral("cover.psd"))
                rest.append(file);
        }
        run(m_service->saveSnapshot(QStringLiteral("The free one"), rest));
    }

    void reservingNeedsAnOnlineProject()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("cover.psd"), QByteArray(100, 'x'));
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());

        const auto outcome = track(m_service->lockFile(QStringLiteral("cover.psd")));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QCOMPARE(outcome->state, GitOperation::State::Failed);
        QCOMPARE(outcome->error.kind, UserFacingError::Kind::NotAllowed);
    }

    void onlySomebodyWhoHoldsAFileCanGiveItBack()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("cover.psd"), QByteArray(100, 'x'));
        repo.commitAll(QStringLiteral("First"));
        repo.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"),
                  QStringLiteral("https://example.invalid/project.git")});
        open(repo.root());
        m_service->state()->setLocks({heldBy(QStringLiteral("cover.psd"), QStringLiteral("ada"), false)});

        const auto outcome = track(m_service->unlockFile(QStringLiteral("cover.psd")));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QCOMPARE(outcome->state, GitOperation::State::Failed);
        QVERIFY2(outcome->error.title().contains(QStringLiteral("ada")), qPrintable(outcome->error.title()));
    }

    void forgetsReservationsInAProjectThatCantHaveAny()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        open(repo.root());
        m_service->state()->setLocks({heldBy(QStringLiteral("cover.psd"), QStringLiteral("ada"), false)});

        run(m_service->refreshLocks()); // no online copy: nothing can be reserved
        QVERIFY(m_service->state()->locks().isEmpty());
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
    bool m_hasLfs = false;
};

QTEST_GUILESS_MAIN(TestLargeFiles)
#include "tst_largefiles.moc"
