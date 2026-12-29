#include "core/coordination/ReadOnlyGuard.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;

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

bool writable(const TempRepo &repo, const QString &path)
{
    return QFileInfo(repo.path(path)).isWritable();
}

} // namespace

class TestReadOnlyGuard : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
    }

    // ---- Pure ----

    void othersOnlyAndInsideTheProject()
    {
        const QList<FileLock> locks{
            lockOn(QStringLiteral("art/Kapak.psd"), false), lockOn(QStringLiteral("notes.txt"), true),
            lockOn(QStringLiteral("../outside.txt"), false), lockOn(QStringLiteral("/etc/hosts"), false),
            lockOn(QStringLiteral("a/./b.txt"), false),     lockOn(QStringLiteral("Ağaç.fbx"), false),
        };
        QCOMPARE(ReadOnlyGuard::othersReserved(locks), QStringList({QStringLiteral("art/Kapak.psd"), QStringLiteral("Ağaç.fbx")}));
    }

    void plansProtectReleaseAndKeep()
    {
        const QHash<QString, ReadOnlyGuard::OnDisk> disk{
            {QStringLiteral("held.psd"), {true, true}},        // someone holds it, still writable
            {QStringLiteral("kept.psd"), {true, false}},       // marked and read-only
            {QStringLiteral("rewritten.psd"), {true, true}},   // marked, written anew by a checkout
            {QStringLiteral("given.psd"), {true, false}},      // marked, given back
            {QStringLiteral("mine.txt"), {true, false}},       // read-only by the person, not marked
            {QStringLiteral("gone.psd"), {false, false}},      // marked, no longer on disk
        };
        const QStringList reserved{QStringLiteral("held.psd"), QStringLiteral("kept.psd"), QStringLiteral("rewritten.psd"),
                                   QStringLiteral("mine.txt"), QStringLiteral("gone.psd")};
        const QList<ReadOnlyGuard::Marked> marked{{QStringLiteral("kept.psd"), 0644}, {QStringLiteral("rewritten.psd"), 0644},
                                                  {QStringLiteral("given.psd"), 0644}, {QStringLiteral("gone.psd"), 0644}};
        const ReadOnlyGuard::Plan plan = ReadOnlyGuard::plan(reserved, marked, [&disk](const QString &path) { return disk.value(path); });
        QCOMPARE(plan.protect, QStringList({QStringLiteral("rewritten.psd"), QStringLiteral("held.psd")}));
        QCOMPARE(plan.release, QList<ReadOnlyGuard::Marked>({{QStringLiteral("given.psd"), 0644}}));
        QCOMPARE(plan.keep, QList<ReadOnlyGuard::Marked>({{QStringLiteral("kept.psd"), 0644}}));
    }

    void recordRoundTrips()
    {
        const QList<ReadOnlyGuard::Marked> marked{{QStringLiteral("art/Kapak çizim.psd"), 0x7644}, {QStringLiteral("b.txt"), 0x6644}};
        QCOMPARE(ReadOnlyGuard::readRecord(ReadOnlyGuard::record(marked)), marked);
        QVERIFY(ReadOnlyGuard::readRecord("not json").isEmpty());
        QVERIFY(ReadOnlyGuard::readRecord(R"({"files":[{"path":"../x","permissions":1}]})").isEmpty());
    }

    // ---- On disk ----

    void protectsAndReleasesOnDisk()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("art/Kapak çizim.psd"), "picture");
        repo.writeFile(QStringLiteral("notes.txt"), "words");
        repo.writeFile(QStringLiteral("own.txt"), "mine");
        repo.commitAll(QStringLiteral("first"));
        QTemporaryDir local;
        QVERIFY(local.isValid());

        // The person made own.txt read-only themselves: GitEase leaves it as it is.
        const QString own = repo.path(QStringLiteral("own.txt"));
        QVERIFY(QFile::setPermissions(own, QFile::permissions(own) & ~(QFileDevice::WriteOwner | QFileDevice::WriteUser | QFileDevice::WriteGroup | QFileDevice::WriteOther)));

        const QList<FileLock> held{lockOn(QStringLiteral("art/Kapak çizim.psd"), false), lockOn(QStringLiteral("notes.txt"), true),
                                   lockOn(QStringLiteral("own.txt"), false)};
        QCOMPARE(ReadOnlyGuard::apply(repo.root(), local.path(), held, true), QStringList({QStringLiteral("art/Kapak çizim.psd")}));
        QVERIFY(!writable(repo, QStringLiteral("art/Kapak çizim.psd")));
        QVERIFY(writable(repo, QStringLiteral("notes.txt"))); // the person's own reservation
        QVERIFY(QFile::exists(QDir(local.path()).filePath(QString(ReadOnlyGuard::kRecordFile))));

        // Nothing to do the second time.
        QVERIFY(ReadOnlyGuard::apply(repo.root(), local.path(), held, true).isEmpty());

        // Git can still change it, and the mark comes back afterwards.
        const QString cover = repo.path(QStringLiteral("art/Kapak çizim.psd"));
        QVERIFY(QFile::setPermissions(cover, QFile::permissions(cover) | QFileDevice::WriteOwner | QFileDevice::WriteUser));
        QVERIFY(QFile::remove(cover));
        repo.git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("HEAD"), QStringLiteral("--"), QStringLiteral("art/Kapak çizim.psd")});
        QVERIFY(writable(repo, QStringLiteral("art/Kapak çizim.psd")));
        QCOMPARE(ReadOnlyGuard::apply(repo.root(), local.path(), held, true), QStringList({QStringLiteral("art/Kapak çizim.psd")}));
        QVERIFY(!writable(repo, QStringLiteral("art/Kapak çizim.psd")));

        // Given back: writable again, and the record is gone; own.txt stays read-only.
        QCOMPARE(ReadOnlyGuard::apply(repo.root(), local.path(), {lockOn(QStringLiteral("notes.txt"), true)}, true),
                 QStringList({QStringLiteral("art/Kapak çizim.psd")}));
        QVERIFY(writable(repo, QStringLiteral("art/Kapak çizim.psd")));
        QVERIFY(!writable(repo, QStringLiteral("own.txt")));
        QVERIFY(!QFile::exists(QDir(local.path()).filePath(QString(ReadOnlyGuard::kRecordFile))));
        QFile::setPermissions(own, QFile::permissions(own) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
    }

    void notOnlineReleasesEverything()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.psd"), "picture");
        repo.commitAll(QStringLiteral("first"));
        QTemporaryDir local;
        QVERIFY(local.isValid());
        const QList<FileLock> held{lockOn(QStringLiteral("a.psd"), false)};
        ReadOnlyGuard::apply(repo.root(), local.path(), held, true);
        QVERIFY(!writable(repo, QStringLiteral("a.psd")));
        QCOMPARE(ReadOnlyGuard::apply(repo.root(), local.path(), held, false), QStringList({QStringLiteral("a.psd")}));
        QVERIFY(writable(repo, QStringLiteral("a.psd")));
    }

private:
    QTemporaryDir m_configDir;
};

QTEST_GUILESS_MAIN(TestReadOnlyGuard)
#include "tst_readonlyguard.moc"
