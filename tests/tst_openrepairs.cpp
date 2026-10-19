#include "core/safety/OpenRepairs.h"

#include <QTest>

using namespace gitease::core;

namespace {

/// A clean project on version "main" at snapshot "tip".
RepoStatus cleanOnMain()
{
    RepoStatus status;
    status.versionName = QStringLiteral("main");
    status.headCommit = QStringLiteral("tip");
    return status;
}

/// Work GitEase put aside for `reason` on "main", taken from snapshot `base`.
PutAsideEntry kept(const QString &reason, const QString &base = QStringLiteral("tip"))
{
    PutAsideEntry entry;
    entry.kind = PutAsideEntry::Kind::PutAside;
    entry.reason = reason;
    entry.versionName = QStringLiteral("main");
    entry.baseId = base;
    entry.id = QStringLiteral("work");
    return entry;
}

} // namespace

class TestOpenRepairs : public QObject {
    Q_OBJECT

private slots:
    void aHealthyProjectNeedsNothing()
    {
        QVERIFY(OpenRepairs::plan(cleanOnMain(), {}).isEmpty());
    }

    void settingsGitIsNoLongerInAreCleared()
    {
        RepoStatus status = cleanOnMain();
        status.syncVersion = QStringLiteral("main");
        status.bringInVersion = QStringLiteral("cover");
        status.lineUpPending = QStringLiteral("x");
        status.visitReturnVersion = QStringLiteral("main");
        const OpenRepairs repairs = OpenRepairs::plan(status, {});
        QCOMPARE(repairs.staleSettings, (QStringList{QStringLiteral("syncpending"), QStringLiteral("bringinversion"),
                                                     QStringLiteral("lineuppending"), QStringLiteral("visitreturn")}));
    }

    void decisionsStillOpenKeepTheirSettings()
    {
        RepoStatus status = cleanOnMain();
        status.replaying = true;
        status.syncVersion = QStringLiteral("main");
        QVERIFY(OpenRepairs::plan(status, {kept(QStringLiteral("sync"))}).isEmpty());

        status = cleanOnMain();
        status.merging = true;
        status.bringInVersion = QStringLiteral("cover");
        QVERIFY(OpenRepairs::plan(status, {}).isEmpty());

        status = cleanOnMain();
        status.detached = true;
        status.visitReturnVersion = QStringLiteral("main");
        QVERIFY(OpenRepairs::plan(status, {kept(QStringLiteral("visit"))}).isEmpty());
    }

    void workGitEaseNeverGaveBackComesBack()
    {
        QVERIFY(OpenRepairs::plan(cleanOnMain(), {kept(QStringLiteral("sync"))}).bringBackStrandedWork);
        QVERIFY(OpenRepairs::plan(cleanOnMain(), {kept(QStringLiteral("switch"))}).bringBackStrandedWork);
    }

    void workThatIsNotWaitingForThisFolderStays()
    {
        // Put aside by the person: only they bring it back.
        QVERIFY(!OpenRepairs::plan(cleanOnMain(), {kept(QStringLiteral("manual"))}).bringBackStrandedWork);
        // Taken from another snapshot: it waits for the version to be there again.
        QVERIFY(!OpenRepairs::plan(cleanOnMain(), {kept(QStringLiteral("switch"), QStringLiteral("older"))}).bringBackStrandedWork);
        // Another version's work.
        PutAsideEntry other = kept(QStringLiteral("switch"));
        other.versionName = QStringLiteral("cover");
        QVERIFY(!OpenRepairs::plan(cleanOnMain(), {other}).bringBackStrandedWork);
        // A safety backup is never brought back by itself.
        PutAsideEntry backup = kept(QStringLiteral("switch"));
        backup.kind = PutAsideEntry::Kind::Backup;
        QVERIFY(!OpenRepairs::plan(cleanOnMain(), {backup}).bringBackStrandedWork);
    }

    void workOfACutOffSyncComesBackOntoTheNewerSnapshot()
    {
        RepoStatus status = cleanOnMain();
        status.syncVersion = QStringLiteral("main");
        const OpenRepairs repairs = OpenRepairs::plan(status, {kept(QStringLiteral("sync"), QStringLiteral("older"))});
        QVERIFY(repairs.bringBackStrandedWork);
        QVERIFY(repairs.allowMovedBase);
        // Without a sync that was cut off, work taken from another snapshot waits.
        QVERIFY(!OpenRepairs::plan(cleanOnMain(), {kept(QStringLiteral("sync"), QStringLiteral("older"))}).bringBackStrandedWork);
        // A cut-off sync says nothing about work a switch left.
        QVERIFY(!OpenRepairs::plan(status, {kept(QStringLiteral("switch"), QStringLiteral("older"))}).bringBackStrandedWork);
    }

    void unsavedWorkOrOpenDecisionsKeepItAside()
    {
        RepoStatus status = cleanOnMain();
        status.files.append({QStringLiteral("story.txt"), {}, ChangeKind::Modified, '.', 'M'});
        QVERIFY(!OpenRepairs::plan(status, {kept(QStringLiteral("sync"))}).bringBackStrandedWork);

        status = cleanOnMain();
        status.pendingBringBack = QStringLiteral("refs/gitease/aside/x");
        QVERIFY(!OpenRepairs::plan(status, {kept(QStringLiteral("sync"))}).bringBackStrandedWork);
    }
};

QTEST_GUILESS_MAIN(TestOpenRepairs)
#include "tst_openrepairs.moc"
