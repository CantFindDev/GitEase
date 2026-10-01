#include "core/local/GiteaseFolder.h"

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

QTEST_GUILESS_MAIN(TestGiteaseFolder)
#include "tst_giteasefolder.moc"
