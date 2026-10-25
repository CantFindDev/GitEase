#include "core/process/GitIdentity.h"
#include "core/fs/FileSystemProbe.h"
#include "core/model/FileTreeModel.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitService.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <functional>
#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

QList<FileChange> filesNamed(const RepoStatus &status, const QStringList &paths)
{
    QList<FileChange> result;
    for (const FileChange &file : status.files) {
        if (paths.contains(file.path))
            result.append(file);
    }
    return result;
}

QStringList changedPaths(const RepoStatus &status)
{
    QStringList result;
    for (const FileChange &file : status.files)
        result.append(file.path);
    result.sort();
    return result;
}

} // namespace

class TestSnapshots : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        // Keep the machine's own git settings (name, autocrlf, hooks...) out of these tests.
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    void init()
    {
        QFile::remove(m_configDir.filePath(QStringLiteral("gitconfig")));
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
    }

    void cleanup() { m_service.reset(); }

    // ---- FMOD Studio projects (docs/16) ----

    void readsBothSidesOfAnFmodProject()
    {
        TempRepo repo(QStringLiteral("ses projesi"));
        QVERIFY(repo.isValid());
        const QString folder = QStringLiteral("Ses dosyaları/Oyun/Metadata");
        const QString event = folder + QStringLiteral("/Event/{040b1306-39d4-4bec-9338-12d5ef1e5c49}.xml");
        const auto eventFile = [](const QByteArray &volume) {
            return QByteArray("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<objects serializationModel=\"Studio.02.03.00\">\n"
                              "<object class=\"Event\" id=\"{040b1306-39d4-4bec-9338-12d5ef1e5c49}\">"
                              "<property name=\"name\"><value>Rüzgâr</value></property>"
                              "<property name=\"volume\"><value>") + volume + QByteArray("</value></property></object>\n</objects>\n");
        };
        repo.writeFile(QStringLiteral("Ses dosyaları/Oyun/Oyun.fspro"), "<?xml version=\"1.0\"?>\n<objects serializationModel=\"Studio.02.03.00\" />\n");
        repo.writeFile(event, eventFile("-3"));
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(event, eventFile("-6"));
        repo.commitAll(QStringLiteral("quieter"));
        repo.writeFile(event, eventFile("-9"));
        open(repo.root());

        const auto load = [&](const Snapshot &snapshot) {
            FmodFiles files;
            const auto outcome = track(m_service->loadFmodChanges(folder, snapshot, [&files](const FmodFiles &read) { files = read; }));
            [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
            if (!outcome->succeeded())
                QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
            return files;
        };
        const auto volumeChange = [](const FmodFiles &files) {
            const FmodChanges changes = FmodProjects::compare(FmodProjects::parse(files.before), FmodProjects::parse(files.now));
            if (changes.things.size() != 1 || changes.things.first().details.size() != 1)
                return QString();
            const FmodDetail &detail = changes.things.first().details.first();
            return changes.things.first().path + QLatin1Char(' ') + detail.before + QLatin1Char('>') + detail.now;
        };

        // A saved snapshot against the one before it.
        Snapshot latest;
        latest.id = QString::fromUtf8(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")})).trimmed();
        latest.parents = {QString::fromUtf8(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")})).trimmed()};
        FmodFiles files = load(latest);
        QCOMPARE(files.now.keys(), QStringList{event});
        QCOMPARE(volumeChange(files), QStringLiteral("event:/Rüzgâr -3>-6"));

        // The project folder against the latest snapshot.
        QCOMPARE(volumeChange(load(Snapshot())), QStringLiteral("event:/Rüzgâr -6>-9"));

        // The first snapshot has nothing before it.
        Snapshot first;
        first.id = latest.parents.first();
        files = load(first);
        QVERIFY(files.before.isEmpty());
        const FmodChanges added = FmodProjects::compare(FmodProjects::parse(files.before), FmodProjects::parse(files.now));
        QCOMPARE(added.things.size(), 1);
        QCOMPARE(added.things.first().kind, FmodThingChange::Kind::Added);

        // A copy of the project as the first snapshot had it, for FMOD Studio to open.
        QVERIFY(files.nowRevision == first.id);
        QString fspro;
        auto copied = track(m_service->copyFmodProject(QStringLiteral("Ses dosyaları/Oyun"), first.id, [&fspro](const QString &path) { fspro = path; }));
        QTRY_VERIFY_WITH_TIMEOUT(copied->finished, 30000);
        QVERIFY2(copied->succeeded(), qPrintable(copied->error.details));
        QVERIFY(fspro.endsWith(QStringLiteral("/Oyun/Oyun.fspro")));
        QVERIFY(!fspro.startsWith(repo.root()) || fspro.contains(QStringLiteral("/.git/")));
        QFile copiedEvent(QFileInfo(fspro).absolutePath() + QStringLiteral("/Metadata/Event/{040b1306-39d4-4bec-9338-12d5ef1e5c49}.xml"));
        QVERIFY(copiedEvent.open(QIODevice::ReadOnly));
        QVERIFY(copiedEvent.readAll().contains("<value>-3</value>"));
        QString again;
        copied = track(m_service->copyFmodProject(QStringLiteral("Ses dosyaları/Oyun"), first.id, [&again](const QString &path) { again = path; }));
        QTRY_VERIFY_WITH_TIMEOUT(copied->finished, 30000);
        QCOMPARE(again, fspro);

        // Put aside: the changed event and a new one GitEase keeps apart as a new file.
        const QString newEvent = folder + QStringLiteral("/Event/{11111111-2222-3333-4444-555555555555}.xml");
        repo.writeFile(newEvent, eventFile("0").replace("040b1306-39d4-4bec-9338-12d5ef1e5c49", "11111111-2222-3333-4444-555555555555")
                                     .replace("Rüzgâr", "Kum"));
        const auto aside = track(m_service->putAside());
        QTRY_VERIFY_WITH_TIMEOUT(aside->finished, 30000);
        QVERIFY2(aside->succeeded(), qPrintable(aside->error.details));
        QVERIFY(!m_service->state()->putAside().isEmpty());
        FmodFiles kept;
        const auto loaded = track(m_service->loadPutAsideFmodChanges(folder, m_service->state()->putAside().first(),
                                                                     [&kept](const FmodFiles &read) { kept = read; }));
        QTRY_VERIFY_WITH_TIMEOUT(loaded->finished, 30000);
        QVERIFY2(loaded->succeeded(), qPrintable(loaded->error.details));
        const FmodChanges keptChanges = FmodProjects::compare(FmodProjects::parse(kept.before), FmodProjects::parse(kept.now));
        QStringList paths;
        for (const FmodThingChange &thing : keptChanges.things)
            paths.append(thing.path);
        QCOMPARE(paths, (QStringList{QStringLiteral("event:/Kum"), QStringLiteral("event:/Rüzgâr")}));
    }

    void copiesAnFmodProjectWithBigFiles()
    {
        QProcess lfs;
        lfs.start(TempRepo::gitPath(), {QStringLiteral("lfs"), QStringLiteral("version")});
        if (!lfs.waitForFinished(30000) || lfs.exitCode() != 0)
            QSKIP("git-lfs is not installed");
        TempRepo repo(QStringLiteral("büyük ses"));
        QVERIFY(repo.isValid());
        repo.git({QStringLiteral("lfs"), QStringLiteral("install"), QStringLiteral("--local")});
        repo.writeFile(QStringLiteral(".gitattributes"), "*.wav filter=lfs diff=lfs merge=lfs -text\n");
        repo.writeFile(QStringLiteral("Ses/Oyun.fspro"), "<?xml version=\"1.0\"?>\n<objects serializationModel=\"Studio.02.03.00\" />\n");
        const QByteArray wave = QByteArray("RIFF") + QByteArray(4096, 'x');
        repo.writeFile(QStringLiteral("Ses/Assets/adım.wav"), wave);
        repo.commitAll(QStringLiteral("sounds"));
        QVERIFY(repo.git({QStringLiteral("cat-file"), QStringLiteral("-p"), QStringLiteral("HEAD:Ses/Assets/adım.wav")}).startsWith("version https://git-lfs"));
        open(repo.root());
        const QString head = QString::fromUtf8(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")})).trimmed();
        QString fspro;
        const auto copied = track(m_service->copyFmodProject(QStringLiteral("Ses"), head, [&fspro](const QString &path) { fspro = path; }));
        QTRY_VERIFY_WITH_TIMEOUT(copied->finished, 30000);
        QVERIFY2(copied->succeeded(), qPrintable(copied->error.details));
        QFile copy(QFileInfo(fspro).absolutePath() + QStringLiteral("/Assets/adım.wav"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), wave); // the sound itself, not its pointer
    }

    // ---- Save snapshot ----

    void savesOnlyTheChosenFiles()
    {
        TempRepo repo(QStringLiteral("anlık görüntü projesi"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a1\n");
        repo.writeFile(QStringLiteral("b.txt"), "b1\n");
        repo.commitAll(QStringLiteral("first"));

        repo.writeFile(QStringLiteral("a.txt"), "a2\n");
        repo.writeFile(QStringLiteral("b.txt"), "b2\n");
        repo.writeFile(QStringLiteral("yeni klasör/not ğüş.txt"), "merhaba\n");
        RepoStatus status = open(repo.root());
        QCOMPARE(status.files.size(), 3);

        const QString message = QStringLiteral("Bölüm 3 bitti\n\nKapak rengi değişti.");
        const auto saved = track(m_service->saveSnapshot(
            message, filesNamed(status, {QStringLiteral("a.txt"), QStringLiteral("yeni klasör/not ğüş.txt")})));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));

        QCOMPARE(changedPaths(m_service->state()->status()), QStringList{QStringLiteral("b.txt")});
        const QString committed = QString::fromUtf8(repo.git({QStringLiteral("-c"), QStringLiteral("core.quotepath=false"),
                                                              QStringLiteral("show"), QStringLiteral("--name-only"),
                                                              QStringLiteral("--format="), QStringLiteral("HEAD")}));
        QCOMPARE(committed.split(QLatin1Char('\n'), Qt::SkipEmptyParts),
                 (QStringList{QStringLiteral("a.txt"), QStringLiteral("yeni klasör/not ğüş.txt")}));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%B")})).trimmed(),
                 message);
    }

    void savesDeletionsAndRenames()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("old name.txt"), "content\n");
        repo.writeFile(QStringLiteral("gone.txt"), "bye\n");
        repo.commitAll(QStringLiteral("first"));
        repo.git({QStringLiteral("mv"), QStringLiteral("old name.txt"), QStringLiteral("new name.txt")});
        QVERIFY(QFile::remove(repo.path(QStringLiteral("gone.txt"))));

        const RepoStatus status = open(repo.root());
        QCOMPARE(status.files.size(), 2);
        const auto saved = track(m_service->saveSnapshot(QStringLiteral("tidy up"), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));

        QVERIFY(m_service->state()->status().files.isEmpty());
        const QString tree = QString::fromUtf8(repo.git({QStringLiteral("ls-tree"), QStringLiteral("--name-only"), QStringLiteral("HEAD")}));
        QCOMPARE(tree.trimmed(), QStringLiteral("new name.txt"));
    }

    void firstSnapshotInNewProject()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("keep.txt"), "1");
        repo.writeFile(QStringLiteral("later.txt"), "2");
        const RepoStatus status = open(repo.root());
        QVERIFY(!status.hasFirstSnapshot());

        const auto saved = track(m_service->saveSnapshot(QStringLiteral("start"), filesNamed(status, {QStringLiteral("keep.txt")})));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));
        QVERIFY(m_service->state()->status().hasFirstSnapshot());
        QCOMPARE(changedPaths(m_service->state()->status()), QStringList{QStringLiteral("later.txt")});
    }

    void missingIdentityBlocksSaveWithoutSideEffects()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "1");
        repo.commitAll(QStringLiteral("first"));
        repo.git({QStringLiteral("config"), QStringLiteral("--unset"), QStringLiteral("user.name")});
        repo.writeFile(QStringLiteral("a.txt"), "2");
        const QByteArray headBefore = repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

        const RepoStatus status = open(repo.root());
        const auto saved = track(m_service->saveSnapshot(QStringLiteral("try"), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QCOMPARE(saved->error.kind, UserFacingError::Kind::IdentityMissing);
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), headBefore);
        QVERIFY(repo.git({QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only")}).isEmpty());
    }

    void savingIdentityThenSnapshotWorks()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.git({QStringLiteral("config"), QStringLiteral("--unset"), QStringLiteral("user.name")});
        repo.git({QStringLiteral("config"), QStringLiteral("--unset"), QStringLiteral("user.email")});
        repo.writeFile(QStringLiteral("a.txt"), "1");
        const RepoStatus status = open(repo.root());

        const Identity me{QStringLiteral("Ayşe Yılmaz"), QStringLiteral("ayse@example.com")};
        const auto savedIdentity = track(m_service->saveIdentity(me, /*forAllProjects=*/true));
        QTRY_VERIFY_WITH_TIMEOUT(savedIdentity->finished, 30000);
        QVERIFY2(savedIdentity->succeeded(), qPrintable(savedIdentity->error.details));

        Identity readBack;
        const auto read = track(m_service->readIdentity([&](const Identity &identity) { readBack = identity; }));
        QTRY_VERIFY_WITH_TIMEOUT(read->finished, 30000);
        QCOMPARE(readBack.name, me.name);
        QCOMPARE(readBack.email, me.email);

        const auto saved = track(m_service->saveSnapshot(QStringLiteral("first"), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an <%ae>")})).trimmed(),
                 QStringLiteral("Ayşe Yılmaz <ayse@example.com>"));
    }

    void theActiveProfilesNameWinsEverywhere()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.name"), QStringLiteral("Proje Adı")});
        repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.email"), QStringLiteral("proje@example.com")});
        repo.writeFile(QStringLiteral("a.txt"), "1");
        const RepoStatus status = open(repo.root());

        GitIdentity::set(QStringLiteral("İş Profili"), QStringLiteral("is@example.com"));
        Identity readBack;
        const auto read = track(m_service->readIdentity([&](const Identity &identity) { readBack = identity; }));
        QTRY_VERIFY_WITH_TIMEOUT(read->finished, 30000);
        const auto saved = track(m_service->saveSnapshot(QStringLiteral("profile"), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        GitIdentity::set({}, {});
        QCOMPARE(readBack.name, QStringLiteral("İş Profili"));
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an <%ae>|%cn")})).trimmed(),
                 QStringLiteral("İş Profili <is@example.com>|İş Profili"));
        // The project's own settings were never touched.
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.name")})).trimmed(),
                 QStringLiteral("Proje Adı"));
    }

    void savingIdentityForAllProjectsAlsoChangesThisProjectsOwn()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.name"), QStringLiteral("Eski Ad")});
        repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.email"), QStringLiteral("eski@example.com")});
        open(repo.root());

        const Identity me{QStringLiteral("Yeni Ad"), QStringLiteral("yeni@example.com")};
        const auto saved = track(m_service->saveIdentity(me, /*forAllProjects=*/true));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QVERIFY2(saved->succeeded(), qPrintable(saved->error.details));
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.name")})).trimmed(), me.name);
        QCOMPARE(QString::fromUtf8(repo.git({QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("user.email")})).trimmed(), me.email);
    }

    void blockedWithoutMessage()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "1");
        const RepoStatus status = open(repo.root());
        const auto saved = track(m_service->saveSnapshot(QStringLiteral("   "), status.files));
        QTRY_VERIFY_WITH_TIMEOUT(saved->finished, 30000);
        QCOMPARE(saved->error.kind, UserFacingError::Kind::NotAllowed);
    }

    // ---- Discard with safety backup ----

    void discardRestoresFilesAndKeepsBackup()
    {
        TempRepo repo(QStringLiteral("geri al ğ"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("edited.txt"), "original\n");
        repo.writeFile(QStringLiteral("deleted.txt"), "still here\n");
        repo.writeFile(QStringLiteral("moved.txt"), "moving\n");
        repo.writeFile(QStringLiteral("untouched.txt"), "same\n");
        repo.commitAll(QStringLiteral("first"));

        repo.writeFile(QStringLiteral("edited.txt"), "my unsaved work\n");
        QVERIFY(QFile::remove(repo.path(QStringLiteral("deleted.txt"))));
        repo.writeFile(QStringLiteral("yeni klasör/brand new.txt"), "new idea\n");
        repo.git({QStringLiteral("mv"), QStringLiteral("moved.txt"), QStringLiteral("moved again.txt")});

        const RepoStatus status = open(repo.root());
        QCOMPARE(status.files.size(), 4);
        const auto discarded = track(m_service->discardChanges(status.files));
        QTRY_VERIFY_WITH_TIMEOUT(discarded->finished, 30000);
        QVERIFY2(discarded->succeeded(), qPrintable(discarded->error.details));

        QVERIFY(m_service->state()->status().files.isEmpty());
        QCOMPARE(repo.readFile(QStringLiteral("edited.txt")), QByteArray("original\n"));
        QVERIFY(repo.exists(QStringLiteral("deleted.txt")));
        QVERIFY(repo.exists(QStringLiteral("moved.txt")));
        QVERIFY(!repo.exists(QStringLiteral("moved again.txt")));
        QVERIFY(!repo.exists(QStringLiteral("yeni klasör/brand new.txt")));
        QVERIFY(!repo.exists(QStringLiteral("yeni klasör"))); // emptied folder tidied up

        // The backup holds exactly what was thrown away, including the never-saved new file.
        const QStringList refs = QString::fromUtf8(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                                                             SafetyPoints::kRefPrefix}))
                                     .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(refs.size(), 1);
        QCOMPARE(repo.git({QStringLiteral("show"), refs.first() + QStringLiteral(":edited.txt")}), QByteArray("my unsaved work\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), refs.first() + QStringLiteral(":yeni klasör/brand new.txt")}), QByteArray("new idea\n"));
        QCOMPARE(repo.git({QStringLiteral("rev-parse"), refs.first() + QStringLiteral("^")}),
                 repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}));
    }

    void discardOnlyTouchesChosenFiles()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "1\n");
        repo.writeFile(QStringLiteral("b.txt"), "1\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("a.txt"), "2\n");
        repo.writeFile(QStringLiteral("b.txt"), "2\n");

        const RepoStatus status = open(repo.root());
        const auto discarded = track(m_service->discardChanges(filesNamed(status, {QStringLiteral("a.txt")})));
        QTRY_VERIFY_WITH_TIMEOUT(discarded->finished, 30000);
        QVERIFY2(discarded->succeeded(), qPrintable(discarded->error.details));
        QCOMPARE(repo.readFile(QStringLiteral("a.txt")), QByteArray("1\n"));
        QCOMPARE(repo.readFile(QStringLiteral("b.txt")), QByteArray("2\n"));
    }

    void backToBackDiscardsLeaveOneBackupHoldingEveryFile()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        for (const QString &name : {QStringLiteral("a.txt"), QStringLiteral("b.txt"), QStringLiteral("c.txt")})
            repo.writeFile(name, "saved\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("a.txt"), "a work\n");
        repo.writeFile(QStringLiteral("b.txt"), "b work\n");
        repo.writeFile(QStringLiteral("c.txt"), "c work\n");
        repo.writeFile(QStringLiteral("new file.txt"), "new\n");
        open(repo.root());

        for (const QString &name : {QStringLiteral("a.txt"), QStringLiteral("new file.txt"), QStringLiteral("b.txt")}) {
            runOk(m_service->discardChanges(filesNamed(refresh(), {name})));
            QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);
        }

        const QStringList backups = refsUnder(repo, SafetyPoints::kRefPrefix);
        QCOMPARE(backups.size(), 1);
        QCOMPARE(repo.git({QStringLiteral("show"), backups[0] + QStringLiteral(":a.txt")}), QByteArray("a work\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), backups[0] + QStringLiteral(":b.txt")}), QByteArray("b work\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), backups[0] + QStringLiteral(":c.txt")}), QByteArray("c work\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), backups[0] + QStringLiteral(":new file.txt")}), QByteArray("new\n"));
        QCOMPARE(repo.readFile(QStringLiteral("c.txt")), QByteArray("c work\n"));
    }

    void foldingRulesKeepEveryCopy()
    {
        const QDateTime now = QDateTime::currentDateTime();
        PutAsideEntry backup;
        backup.kind = PutAsideEntry::Kind::Backup;
        backup.reason = QStringLiteral("discard");
        backup.versionName = QStringLiteral("main");
        backup.baseId = QStringLiteral("abc");
        backup.when = now.addSecs(-60);
        QVERIFY(SafetyPoints::foldTarget({backup}, QStringLiteral("discard"), QStringLiteral("main"), now));
        QVERIFY(!SafetyPoints::foldTarget({backup}, QStringLiteral("discard"), QStringLiteral("dev"), now));
        QVERIFY(!SafetyPoints::foldTarget({backup}, QStringLiteral("restore"), QStringLiteral("main"), now));
        QVERIFY(!SafetyPoints::foldTarget({backup}, QStringLiteral("discard"), QStringLiteral("main"),
                                          now.addSecs(SafetyPoints::kFoldSeconds + 60)));

        const QSet<QString> a{QStringLiteral("a")};
        const QSet<QString> ab{QStringLiteral("a"), QStringLiteral("b")};
        QCOMPARE(SafetyPoints::foldFromPrevious(ab, {QStringLiteral("b")}, a), std::optional<QSet<QString>>(a));
        QCOMPARE(SafetyPoints::foldFromPrevious(ab, ab, {}), std::optional<QSet<QString>>(QSet<QString>()));
        QVERIFY(!SafetyPoints::foldFromPrevious(ab, {QStringLiteral("b")}, {QStringLiteral("b")}));

        PutAsideEntry older = backup;
        older.when = now.addSecs(-120);
        PutAsideEntry aside = backup;
        aside.kind = PutAsideEntry::Kind::PutAside;
        const QList<PutAsideEntry> folded = SafetyPoints::foldForTimeline({older, aside, backup});
        QCOMPARE(folded.size(), 2);
        QCOMPARE(folded[0].when, backup.when);
        QCOMPARE(folded[0].foldedCount, 1);
        QCOMPARE(folded[1].foldedCount, 0);
    }

    void discardInProjectWithoutSnapshots()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("staged.txt"), "s");
        repo.writeFile(QStringLiteral("loose.txt"), "l");
        repo.git({QStringLiteral("add"), QStringLiteral("staged.txt")});

        const RepoStatus status = open(repo.root());
        QCOMPARE(status.files.size(), 2);
        const auto discarded = track(m_service->discardChanges(status.files));
        QTRY_VERIFY_WITH_TIMEOUT(discarded->finished, 30000);
        QVERIFY2(discarded->succeeded(), qPrintable(discarded->error.details));
        QVERIFY(!repo.exists(QStringLiteral("staged.txt")));
        QVERIFY(!repo.exists(QStringLiteral("loose.txt")));
        QVERIFY(m_service->state()->status().files.isEmpty());
    }

    void aBackupKeepsAnEditOfTheSameSizeInTheSameSecond()
    {
        // Git trusts a file's size and time unless they are as new as its index. The backup copies the
        // index; the copy must keep the index's time, or this edit looks unchanged and is not kept.
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "saved\n");
        // A whole second, so the time can be given back exactly below.
        const QDateTime saved = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() - 5);
        {
            QFile file(repo.path(QStringLiteral("a.txt")));
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(saved, QFileDevice::FileModificationTime));
        }
        repo.commitAll(QStringLiteral("first"));
        open(repo.root());
        const QString index = repo.path(QStringLiteral(".git/index"));
        repo.writeFile(QStringLiteral("a.txt"), "three\n"); // the same size as "saved\n"
        // The same time as git noted for the saved file, and an index just as new: only git's check of
        // entries as new as the index notices the edit.
        for (const QString &path : {repo.path(QStringLiteral("a.txt")), index}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(saved, QFileDevice::FileModificationTime));
        }

        runOk(m_service->discardChanges(refresh().files));
        const QStringList backups = refsUnder(repo, SafetyPoints::kRefPrefix);
        QCOMPARE(backups.size(), 1);
        QCOMPARE(repo.git({QStringLiteral("show"), backups.first() + QStringLiteral(":a.txt")}), QByteArray("three\n"));
    }

    void oldSafetyBackupsBeyondTheCountAreForgottenButPutAsideWorkStays()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "saved\n");
        repo.commitAll(QStringLiteral("first"));
        m_service->setBackupLimits({2, 0});
        open(repo.root());

        repo.writeFile(QStringLiteral("a.txt"), "put aside\n");
        refresh();
        runOk(m_service->putAside());
        for (const QByteArray content : {"one\n", "two\n", "three\n"}) {
            repo.writeFile(QStringLiteral("a.txt"), content);
            runOk(m_service->discardChanges(refresh().files));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);

        const QStringList backups = refsUnder(repo, SafetyPoints::kRefPrefix);
        QCOMPARE(backups.size(), 2);
        QCOMPARE(repo.git({QStringLiteral("show"), backups[0] + QStringLiteral(":a.txt")}), QByteArray("three\n"));
        QCOMPARE(repo.git({QStringLiteral("show"), backups[1] + QStringLiteral(":a.txt")}), QByteArray("two\n"));
        QCOMPARE(refsUnder(repo, SafetyPoints::kAsidePrefix).size(), 1);
        QCOMPARE(m_service->state()->putAside().size(), 3);
    }

    void safetyBackupsOverTheSizeAreForgottenOldestFirst()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("big.bin"), "saved");
        repo.commitAll(QStringLiteral("first"));
        open(repo.root());

        for (int i = 0; i < 3; ++i) {
            repo.writeFile(QStringLiteral("big.bin"), randomBytes(64 * 1024));
            runOk(m_service->discardChanges(refresh().files));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);
        BackupUsage usage;
        runOk(m_service->loadBackupUsage([&](const BackupUsage &measured) { usage = measured; }));
        QCOMPARE(usage.count, 3);
        QVERIFY2(usage.bytes > 3 * 60 * 1024, qPrintable(QString::number(usage.bytes)));

        const QString newest = refsUnder(repo, SafetyPoints::kRefPrefix).constFirst();
        m_service->setBackupLimits({50, 100 * 1024});
        QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);
        QCOMPARE(refsUnder(repo, SafetyPoints::kRefPrefix), QStringList{newest});
    }

    void forgetAllForgetsOnlySafetyBackups()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "saved\n");
        repo.commitAll(QStringLiteral("first"));
        open(repo.root());
        repo.writeFile(QStringLiteral("a.txt"), "thrown away\n");
        runOk(m_service->discardChanges(refresh().files));
        repo.writeFile(QStringLiteral("a.txt"), "put aside\n");
        refresh();
        runOk(m_service->putAside());
        QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);

        runOk(m_service->forgetAllBackups());
        QVERIFY(refsUnder(repo, SafetyPoints::kRefPrefix).isEmpty());
        QCOMPARE(refsUnder(repo, SafetyPoints::kAsidePrefix).size(), 1);
        QCOMPARE(m_service->state()->putAside().size(), 1);
        BackupUsage usage{1, 1};
        runOk(m_service->loadBackupUsage([&](const BackupUsage &measured) { usage = measured; }));
        QCOMPARE(usage, BackupUsage{});
    }

    void safetyRefNames()
    {
        const QString ref = SafetyPoints::makeRefName(QStringLiteral("Switch version: çizim/ana"),
                                                      QDateTime(QDate(2026, 9, 17), QTime(8, 15, 30, 123)));
        QVERIFY(ref.startsWith(QStringLiteral("refs/gitease/backup/20260917-081530-123-")));
        QVERIFY(QRegularExpression(QStringLiteral("^refs/gitease/backup/[0-9]{8}-[0-9]{6}-[0-9]{3}-[0-9a-f]+-[a-z0-9-]+$"))
                    .match(ref).hasMatch());
    }

    // ---- Previews ----

    void previewModifiedText()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("story.txt"), "line one\nline two\nline three\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("story.txt"), "line one\nline 2\nline three\n");

        const FileDiff diff = loadDiffFor(repo, QStringLiteral("story.txt"));
        QCOMPARE(diff.kind, FileDiff::Kind::Text);
        QCOMPARE(diff.hunks.size(), 1);
        const QList<DiffLine> &lines = diff.hunks.first().lines;
        QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const DiffLine &l) {
            return l.type == DiffLine::Type::Removed && l.text == QLatin1StringView("line two");
        }));
        QVERIFY(std::any_of(lines.cbegin(), lines.cend(), [](const DiffLine &l) {
            return l.type == DiffLine::Type::Added && l.text == QLatin1StringView("line 2");
        }));
        // The folder's file is not in Git yet, so its id is the one it was last saved as.
        QCOMPARE(diff.objectId.size(), 40);
        QVERIFY(diff.objectIdIsLastSaved);
    }

    void previewLineEndingsOnly()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "one\ntwo\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("notes.txt"), "one\r\ntwo\r\n");

        QCOMPARE(loadDiffFor(repo, QStringLiteral("notes.txt")).kind, FileDiff::Kind::LineEndingsOnly);
    }

    void previewNewTextAndBinaryFiles()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("base.txt"), "x");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("fikir.txt"), "birinci\nikinci\n");
        repo.writeFile(QStringLiteral("brushes.abr"), QByteArray("ABR\0\0\1\2", 7));

        const FileDiff text = loadDiffFor(repo, QStringLiteral("fikir.txt"));
        QCOMPARE(text.kind, FileDiff::Kind::Text);
        QCOMPARE(text.hunks.first().lines.size(), 2);
        QCOMPARE(text.afterSize, qint64(15));

        const FileDiff binary = loadDiffFor(repo, QStringLiteral("brushes.abr"));
        QCOMPARE(binary.kind, FileDiff::Kind::Binary);
        QCOMPARE(binary.afterSize, qint64(7));
    }

    void previewModifiedBinary()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("brushes.abr"), QByteArray("ABR\0\1old", 8));
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("brushes.abr"), QByteArray("ABR\0\1newer", 10));
        QCOMPARE(loadDiffFor(repo, QStringLiteral("brushes.abr")).kind, FileDiff::Kind::Binary);
    }

    void previewPhotoshopAsPicture()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("cover.psd"), QByteArray("8BPS\0\1old", 9));
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("cover.psd"), QByteArray("8BPS\0\1newer", 11));
        // The bytes go to the picture viewer, which decodes the flattened copy itself.
        const FileDiff diff = loadDiffFor(repo, QStringLiteral("cover.psd"));
        QCOMPARE(diff.kind, FileDiff::Kind::Image);
        QCOMPARE(diff.afterData, QByteArray("8BPS\0\1newer", 11));
    }

    void previewVideoAndModelAsFiles()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        const QByteArray oldClip("\0\0\0\x18" "ftypmp42-old", 16);
        const QByteArray newClip("\0\0\0\x18" "ftypmp42-newer", 18);
        repo.writeFile(QStringLiteral("clips/intro.mp4"), oldClip);
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("clips/intro.mp4"), newClip);
        repo.writeFile(QStringLiteral("models/chair.fbx"), QByteArray("FBX\0\0\1\2", 7));

        // The saved version is copied out to a file of the same kind; the new one is the
        // project's own file, so a model still finds the textures beside it.
        const FileDiff video = loadDiffFor(repo, QStringLiteral("clips/intro.mp4"));
        QCOMPARE(video.kind, FileDiff::Kind::Video);
        QVERIFY(video.beforeFile.endsWith(QStringLiteral(".mp4")));
        QFile copy(video.beforeFile);
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), oldClip);
        QCOMPARE(video.beforeSize, qint64(oldClip.size()));
        QCOMPARE(QFileInfo(video.afterFile).canonicalFilePath(),
                 QFileInfo(repo.root() + QStringLiteral("/clips/intro.mp4")).canonicalFilePath());
        QCOMPARE(video.afterSize, qint64(newClip.size()));
        QVERIFY(video.beforeData.isEmpty() && video.afterData.isEmpty());

        const FileDiff model = loadDiffFor(repo, QStringLiteral("models/chair.fbx"));
        QCOMPARE(model.kind, FileDiff::Kind::Model);
        QVERIFY(model.beforeFile.isEmpty());
        QCOMPARE(model.beforeSize, qint64(-1));
        QCOMPARE(model.afterSize, qint64(7));
    }

    void previewImageBeforeAndAfter()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        const QByteArray before("\x89PNG-before", 11);
        const QByteArray after("\x89PNG-after!!", 12);
        repo.writeFile(QStringLiteral("art/logo.png"), before);
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("art/logo.png"), after);

        const FileDiff diff = loadDiffFor(repo, QStringLiteral("art/logo.png"));
        QCOMPARE(diff.kind, FileDiff::Kind::Image);
        QCOMPARE(diff.beforeData, before);
        QCOMPARE(diff.afterData, after);
        QCOMPARE(diff.beforeSize, qint64(before.size()));
        QCOMPARE(diff.afterSize, qint64(after.size()));
    }

    void previewDeletedAndRenamed()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("gone.txt"), "a\nb\n");
        repo.writeFile(QStringLiteral("before.txt"), "same content\n");
        repo.commitAll(QStringLiteral("first"));
        QVERIFY(QFile::remove(repo.path(QStringLiteral("gone.txt"))));
        repo.git({QStringLiteral("mv"), QStringLiteral("before.txt"), QStringLiteral("after.txt")});

        const FileDiff deleted = loadDiffFor(repo, QStringLiteral("gone.txt"));
        QCOMPARE(deleted.kind, FileDiff::Kind::Text);
        QCOMPARE(deleted.hunks.first().lines.size(), 2);
        QCOMPARE(deleted.hunks.first().lines.first().type, DiffLine::Type::Removed);

        QCOMPARE(loadDiffFor(repo, QStringLiteral("after.txt")).kind, FileDiff::Kind::RenameOnly);
    }

    void newerPreviewReplacesWaitingOne()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a");
        repo.writeFile(QStringLiteral("b.txt"), "b");
        const RepoStatus status = open(repo.root());

        // Occupy the queue so both previews are still waiting when the second is requested.
        const auto busy = track(m_service->refreshStatus());
        int firstCalls = 0;
        int secondCalls = 0;
        m_service->loadDiff(filesNamed(status, {QStringLiteral("a.txt")}).first(), [&](const FileDiff &) { ++firstCalls; });
        const auto second = track(m_service->loadDiff(filesNamed(status, {QStringLiteral("b.txt")}).first(),
                                                      [&](const FileDiff &) { ++secondCalls; }));
        QTRY_VERIFY_WITH_TIMEOUT(second->finished && busy->finished, 30000);
        QCOMPARE(firstCalls, 0);
        QCOMPARE(secondCalls, 1);
    }

    void previewsFromDifferentScreensDoNotReplaceEachOther()
    {
        // A hidden panel loading its own preview must not throw away the preview the person is
        // waiting for on another panel (found on screen 2026-09-29: Changed files stuck on
        // "Loading preview..." while Put aside loaded its first entry).
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a");
        repo.writeFile(QStringLiteral("b.txt"), "b");
        const RepoStatus status = open(repo.root());

        QObject changesScreen;
        QObject putAsideScreen;
        const auto busy = track(m_service->refreshStatus());
        int changesCalls = 0;
        int putAsideCalls = 0;
        const auto first = track(m_service->loadDiff(filesNamed(status, {QStringLiteral("a.txt")}).first(),
                                                     [&](const FileDiff &) { ++changesCalls; }, &changesScreen));
        const auto second = track(m_service->loadDiff(filesNamed(status, {QStringLiteral("b.txt")}).first(),
                                                      [&](const FileDiff &) { ++putAsideCalls; }, &putAsideScreen));
        QTRY_VERIFY_WITH_TIMEOUT(first->finished && second->finished && busy->finished, 30000);
        QCOMPARE(changesCalls, 1);
        QCOMPARE(putAsideCalls, 1);
    }

    // ---- Capital-letter renames Git can't see ----

    void detectsAndRecordsCaseOnlyRenames()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        if (FileSystemProbe::isCaseSensitive(repo.root()).value_or(true))
            QSKIP("This disk is case-sensitive; Git sees such renames by itself here.");

        repo.writeFile(QStringLiteral("Art/logo.png"), "png");
        repo.commitAll(QStringLiteral("first"));
        // Rename like Explorer/Finder would: only the capital letter changes.
        QVERIFY(QFile::rename(repo.path(QStringLiteral("Art/logo.png")), repo.path(QStringLiteral("Art/tmp.png"))));
        QVERIFY(QFile::rename(repo.path(QStringLiteral("Art/tmp.png")), repo.path(QStringLiteral("Art/Logo.png"))));

        const RepoStatus status = open(repo.root());
        QVERIFY2(status.files.isEmpty(), "git itself doesn't see the rename on this disk");
        // The check runs in the background after the refresh, so its answer comes a moment later.
        QTRY_COMPARE_WITH_TIMEOUT(m_service->state()->caseMismatches().size(), 1, 10000);
        const QList<CaseMismatch> mismatches = m_service->state()->caseMismatches();
        QCOMPARE(mismatches.first(), (CaseMismatch{QStringLiteral("Art/logo.png"), QStringLiteral("Art/Logo.png")}));

        const auto included = track(m_service->includeCaseRenames(mismatches));
        QTRY_VERIFY_WITH_TIMEOUT(included->finished, 30000);
        QVERIFY2(included->succeeded(), qPrintable(included->error.details));
        const RepoStatus after = m_service->state()->status();
        QCOMPARE(after.files.size(), 1);
        QCOMPARE(after.files.first().kind, ChangeKind::Renamed);
        QCOMPARE(after.files.first().path, QStringLiteral("Art/Logo.png"));
        QTRY_VERIFY_WITH_TIMEOUT(m_service->state()->caseMismatches().isEmpty(), 10000);
    }

    // ---- A file's own versions (docs/ui/06 §4) ----

    void aFilesVersionsCanBeComparedAndBroughtBackAsACopy()
    {
        TempRepo repo(QStringLiteral("sürümler ğ"));
        QVERIFY(repo.isValid());
        const QString path = QStringLiteral("Karakterler/göbek.txt");
        repo.writeFile(path, "one\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("other.txt"), "x\n");
        repo.commitAll(QStringLiteral("unrelated"));
        repo.writeFile(path, "two\n");
        repo.commitAll(QStringLiteral("second"));
        repo.writeFile(path, "mine, unsaved\n");
        open(repo.root());

        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };

        // Only the snapshots that touched the file, newest first.
        QList<Snapshot> history;
        runOk(m_service->loadFileHistory(path, [&](const QList<FileVersion> &found) {
            for (const FileVersion &version : found)
                history.append(version.snapshot);
        }));
        QCOMPARE(history.size(), 2);
        QCOMPARE(history.at(0).subject, QStringLiteral("second"));
        QCOMPARE(history.at(1).subject, QStringLiteral("first"));

        // An old version against what is in the folder now.
        FileDiff diff;
        runOk(m_service->loadFileVersionDiff(history.at(1), FileChange{path, {}, ChangeKind::Modified},
                                             [&](const FileDiff &loaded) { diff = loaded; }));
        QCOMPARE(diff.kind, FileDiff::Kind::Text);
        QStringList removed;
        QStringList added;
        for (const DiffHunk &hunk : diff.hunks) {
            for (const DiffLine &line : hunk.lines) {
                if (line.type == DiffLine::Type::Removed)
                    removed << line.text;
                else if (line.type == DiffLine::Type::Added)
                    added << line.text;
            }
        }
        QCOMPARE(removed, QStringList{QStringLiteral("one")});
        QCOMPARE(added, QStringList{QStringLiteral("mine, unsaved")});

        // Brought back as a copy beside it: the original, unsaved work and all, is untouched.
        QString copy;
        runOk(m_service->restoreFileAsCopy(history.at(1), path, [&](const QString &written) { copy = written; }));
        QVERIFY2(copy.startsWith(QStringLiteral("Karakterler/göbek (")) && copy.endsWith(QStringLiteral(").txt")), qPrintable(copy));
        QCOMPARE(repo.readFile(copy), QByteArray("one\n"));
        QCOMPARE(repo.readFile(path), QByteArray("mine, unsaved\n"));
        QVERIFY(changedPaths(m_service->state()->status()).contains(copy));
        // It arrives unticked: nobody chose to save it yet.
        const QModelIndex copyRow = m_service->state()->changedFiles()->indexForPath(copy);
        QVERIFY(copyRow.isValid());
        QCOMPARE(copyRow.data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Unchecked);

        // Twice: a second name, never the first one overwritten.
        QString second;
        runOk(m_service->restoreFileAsCopy(history.at(1), path, [&](const QString &written) { second = written; }));
        QVERIFY(second != copy);
        QVERIFY2(second.endsWith(QStringLiteral(" 2).txt")), qPrintable(second));
        QCOMPARE(repo.readFile(second), QByteArray("one\n"));
    }

    void aFilesVersionsFollowItThroughARename()
    {
        TempRepo repo(QStringLiteral("adı değişen"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("old name.txt"), "first words\n");
        repo.commitAll(QStringLiteral("first"));
        repo.writeFile(QStringLiteral("Yeni/new name.txt"), "first words\n");
        repo.git({QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("old name.txt")});
        repo.commitAll(QStringLiteral("renamed"));
        repo.writeFile(QStringLiteral("Yeni/new name.txt"), "first words\nmore\n");
        repo.commitAll(QStringLiteral("more"));
        open(repo.root());

        const auto runOk = [](GitOperation *operation) {
            const auto outcome = track(operation);
            QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
            QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.details));
        };
        const QString path = QStringLiteral("Yeni/new name.txt");
        QList<FileVersion> versions;
        runOk(m_service->loadFileHistory(path, [&](const QList<FileVersion> &found) { versions = found; }));
        QCOMPARE(versions.size(), 3);
        QCOMPARE(versions.last().snapshot.subject, QStringLiteral("first"));
        QCOMPARE(versions.last().path, QStringLiteral("old name.txt"));
        QCOMPARE(versions.first().path, path);

        QString copy;
        runOk(m_service->restoreFileAsCopy(versions.last().snapshot, path, [&](const QString &written) { copy = written; },
                                           versions.last().path));
        QCOMPARE(repo.readFile(copy), QByteArray("first words\n"));

        runOk(m_service->restoreFileFromSnapshot(versions.last().snapshot, path, versions.last().path));
        QCOMPARE(repo.readFile(path), QByteArray("first words\n"));
    }

private:
    /// Runs `operation` to the end and fails the test unless it succeeded.
    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
    }

    /// Reads the project's status again and returns it.
    RepoStatus refresh()
    {
        runOk(m_service->refreshStatus());
        return m_service->state()->status();
    }

    /// The refs under `prefix`, newest first by name.
    static QStringList refsUnder(const TempRepo &repo, const QString &prefix)
    {
        QStringList refs = QString::fromUtf8(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), prefix}))
                               .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        std::sort(refs.begin(), refs.end(), std::greater<>());
        return refs;
    }

    /// Bytes that do not compress, so each backup of them takes its full size on disk.
    static QByteArray randomBytes(int size)
    {
        QByteArray bytes(size, Qt::Uninitialized);
        QRandomGenerator::global()->fillRange(reinterpret_cast<quint32 *>(bytes.data()), size / 4);
        return bytes;
    }

    RepoStatus open(const QString &root)
    {
        const auto outcome = track(m_service->openRepository(root));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return m_service->state()->status();
    }

    FileDiff loadDiffFor(const TempRepo &repo, const QString &path)
    {
        const RepoStatus status = open(repo.root());
        const QList<FileChange> match = filesNamed(status, {path});
        if (match.isEmpty()) {
            QTest::qFail(qPrintable(QStringLiteral("%1 is not in the changed files").arg(path)), __FILE__, __LINE__);
            return {};
        }
        FileDiff result;
        const auto outcome = track(m_service->loadDiff(match.first(), [&](const FileDiff &diff) { result = diff; }));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (!outcome->succeeded())
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return result;
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestSnapshots)
#include "tst_snapshots.moc"
