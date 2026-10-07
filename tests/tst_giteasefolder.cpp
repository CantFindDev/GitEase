#include "core/local/GiteaseFolder.h"
#include "core/local/SharedRecords.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

/// Which changes to `.gitease/` GitEase puts back, and the record of its own unsaved files there.
class TestGiteaseFolder : public QObject
{
    Q_OBJECT

private slots:
    void onlyPathsInsideTheFolderCount();
    void handChangesAreRestoredOrRemoved();
    void ownFilesWithTheSameContentStay();
    void conflictsAreLeftForDecisions();
    void theRecordSurvivesARoundTrip();
    void sharedPathsAndTreesAreRead();
    void sharedHistoriesArePutTogetherFileByFile();

private:
    static FileChange change(const QString &path, ChangeKind kind, char index = '.', char worktree = 'M');
};

FileChange TestGiteaseFolder::change(const QString &path, ChangeKind kind, char index, char worktree)
{
    FileChange file;
    file.path = path;
    file.kind = kind;
    file.indexCode = index;
    file.worktreeCode = worktree;
    return file;
}

void TestGiteaseFolder::onlyPathsInsideTheFolderCount()
{
    QVERIFY(isGiteasePath(QStringLiteral(".gitease/notes/a/b.json")));
    QVERIFY(isGiteasePath(QStringLiteral(".gitease/config.json")));
    QVERIFY(!isGiteasePath(QStringLiteral(".gitease")));
    QVERIFY(!isGiteasePath(QStringLiteral(".giteasex/a.json")));
    QVERIFY(!isGiteasePath(QStringLiteral("art/.gitease/a.json")));
}

void TestGiteaseFolder::handChangesAreRestoredOrRemoved()
{
    const QList<FileChange> files{
        change(QStringLiteral(".gitease/notes/a/1.json"), ChangeKind::Modified),
        change(QStringLiteral(".gitease/notes/a/2.json"), ChangeKind::Deleted, '.', 'D'),
        change(QStringLiteral(".gitease/stray.txt"), ChangeKind::New, '?', '?'),
        change(QStringLiteral(".gitease/staged.json"), ChangeKind::New, 'A', '.'),
        change(QStringLiteral("Ağaç.png"), ChangeKind::Modified),
    };
    const GiteaseRepair repair = planGiteaseRepair(files, {}, {});
    QCOMPARE(repair.restore, (QStringList{QStringLiteral(".gitease/notes/a/1.json"), QStringLiteral(".gitease/notes/a/2.json"),
                                          QStringLiteral(".gitease/staged.json")}));
    QCOMPARE(repair.remove, QStringList{QStringLiteral(".gitease/stray.txt")});

    FileChange moved = change(QStringLiteral("outside.json"), ChangeKind::Renamed, 'R', '.');
    moved.originalPath = QStringLiteral(".gitease/notes/a/3.json");
    QCOMPARE(planGiteaseRepair({moved}, {}, {}).restore,
             (QStringList{QStringLiteral("outside.json"), QStringLiteral(".gitease/notes/a/3.json")}));
}

void TestGiteaseFolder::ownFilesWithTheSameContentStay()
{
    const QString held = QStringLiteral(".gitease/notes/a/held.json");
    const QList<FileChange> files{change(held, ChangeKind::New, '?', '?')};
    const QString hash = OwnFiles::hashOf("{}");
    QVERIFY(planGiteaseRepair(files, {{held, hash}}, {{held, hash}}).isEmpty());
    QCOMPARE(planGiteaseRepair(files, {{held, hash}}, {{held, OwnFiles::hashOf("{ }")}}).remove, QStringList{held});
}

void TestGiteaseFolder::conflictsAreLeftForDecisions()
{
    QVERIFY(planGiteaseRepair({change(QStringLiteral(".gitease/notes/a/1.json"), ChangeKind::Conflicted, 'U', 'U')}, {}, {})
                .isEmpty());
}

void TestGiteaseFolder::theRecordSurvivesARoundTrip()
{
    QTemporaryDir dir;
    const QString local = dir.filePath(QStringLiteral("Ağaç/.git/gitease"));
    QVERIFY(!OwnFiles::read(local));
    QVERIFY(OwnFiles::write(local, {}));
    QCOMPARE(OwnFiles::read(local), std::optional(QHash<QString, QString>()));
    const QHash<QString, QString> files{{QStringLiteral(".gitease/notes/a/ş.json"), OwnFiles::hashOf("x")}};
    QVERIFY(OwnFiles::write(local, files));
    QCOMPARE(OwnFiles::read(local), std::optional(files));
}

void TestGiteaseFolder::sharedPathsAndTreesAreRead()
{
    QCOMPARE(SharedRecords::sharedPathOf(QStringLiteral(".gitease/notes/a/b.json")), QStringLiteral("notes/a/b.json"));
    QCOMPARE(SharedRecords::projectPathOf(QStringLiteral("notes/a/b.json")), QStringLiteral(".gitease/notes/a/b.json"));
    QVERIFY(SharedRecords::sharedPathOf(QStringLiteral("story.txt")).isEmpty());
    QVERIFY(SharedRecords::isMirrored(QStringLiteral("config.json")));
    QVERIFY(SharedRecords::isMirrored(QStringLiteral("tags/ada.wav")));
    QVERIFY(!SharedRecords::isMirrored(QStringLiteral("notes/a/b.json")));

    const QByteArray listed = QByteArray("100644 blob 1111\tconfig.json") + '\0' + QByteArray("040000 tree 2222\tnotes") + '\0'
                              + QByteArray("100644 blob 3333\tnotes/ada/ş ğ.json") + '\0';
    const QHash<QString, QString> tree = SharedRecords::parseTree(listed);
    QCOMPARE(tree.size(), 2);
    QCOMPARE(tree.value(QStringLiteral("notes/ada/ş ğ.json")), QStringLiteral("3333"));
    QCOMPARE(SharedRecords::indexInfo(tree),
             QByteArray("100644 1111\tconfig.json") + '\0' + QStringLiteral("100644 3333\tnotes/ada/ş ğ.json").toUtf8() + '\0');

    QTemporaryDir dir;
    const QString localFolder = QDir(dir.path()).filePath(QStringLiteral(".git/gitease"));
    QCOMPARE(SharedRecords::heldFile(localFolder, QStringLiteral(".gitease/notes/a/b.json")),
             QDir(localFolder).filePath(QStringLiteral("held/notes/a/b.json")));
    QCOMPARE(SharedRecords::settingsFile(dir.path(), QStringLiteral("config.json")), QDir(dir.path()).filePath(QStringLiteral(".gitease/config.json")));
    QVERIFY(QDir().mkpath(SharedRecords::mirrorFolder(localFolder)));
    QCOMPARE(SharedRecords::settingsFile(dir.path(), QStringLiteral("config.json")),
             QDir(SharedRecords::mirrorFolder(localFolder)).filePath(QStringLiteral("config.json")));
}

void TestGiteaseFolder::sharedHistoriesArePutTogetherFileByFile()
{
    const QHash<QString, QString> base{{QStringLiteral("config.json"), QStringLiteral("c0")},
                                       {QStringLiteral("notes/a/1.json"), QStringLiteral("n1")},
                                       {QStringLiteral("tags/a.wav"), QStringLiteral("t0")},
                                       {QStringLiteral("notes/a/gone.json"), QStringLiteral("g0")}};
    QHash<QString, QString> ours = base;
    ours.insert(QStringLiteral("config.json"), QStringLiteral("c1"));
    ours.insert(QStringLiteral("notes/a/2.json"), QStringLiteral("n2"));
    ours.insert(QStringLiteral("tags/a.wav"), QStringLiteral("t1"));
    ours.remove(QStringLiteral("notes/a/gone.json"));
    QHash<QString, QString> theirs = base;
    theirs.insert(QStringLiteral("config.json"), QStringLiteral("c2"));
    theirs.insert(QStringLiteral("notes/b/3.json"), QStringLiteral("n3"));
    theirs.insert(QStringLiteral("notes/a/1.json"), QStringLiteral("n1b"));
    theirs.remove(QStringLiteral("tags/a.wav"));

    const SharedRecords::MergePlan plan = SharedRecords::planMerge(base, ours, theirs);
    QCOMPARE(plan.bothChanged, QStringList{QStringLiteral("config.json")});
    QCOMPARE(plan.tree.value(QStringLiteral("config.json")), QStringLiteral("c1")); // until the caller combines it
    QCOMPARE(plan.tree.value(QStringLiteral("notes/a/1.json")), QStringLiteral("n1b"));
    QCOMPARE(plan.tree.value(QStringLiteral("notes/a/2.json")), QStringLiteral("n2"));
    QCOMPARE(plan.tree.value(QStringLiteral("notes/b/3.json")), QStringLiteral("n3"));
    QCOMPARE(plan.tree.value(QStringLiteral("tags/a.wav")), QStringLiteral("t1")); // a change beats a removal
    QVERIFY(!plan.tree.contains(QStringLiteral("notes/a/gone.json")));

    const SharedRecords::MergePlan apart = SharedRecords::planMerge({}, ours, theirs); // no common start
    QVERIFY(apart.bothChanged.contains(QStringLiteral("config.json")));
    QCOMPARE(apart.tree.value(QStringLiteral("notes/a/gone.json")), QStringLiteral("g0"));
}

QTEST_GUILESS_MAIN(TestGiteaseFolder)
#include "tst_giteasefolder.moc"
