#include "core/model/FileTreeModel.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTest>

using namespace gitease::core;
using Role = FileTreeModel::Role;

namespace {

FileChange change(const QString &path, ChangeKind kind = ChangeKind::Modified)
{
    return {path, {}, kind, '.', 'M'};
}

QList<FileChange> sampleFiles()
{
    return {change(QStringLiteral("chapters/chapter-2.txt")), change(QStringLiteral("README.md")),
            change(QStringLiteral("art/characters/villain.png"), ChangeKind::New),
            change(QStringLiteral("chapters/chapter-1.txt")), change(QStringLiteral("old-draft.txt"), ChangeKind::Deleted),
            change(QStringLiteral("art/characters/hero.png"))};
}

QStringList childNames(const FileTreeModel &model, const QModelIndex &parent = {})
{
    QStringList names;
    for (int row = 0; row < model.rowCount(parent); ++row)
        names.append(model.index(row, 0, parent).data(Role::PathRole).toString());
    return names;
}

QStringList paths(const QList<FileChange> &files)
{
    QStringList result;
    for (const FileChange &file : files)
        result.append(file.path);
    result.sort();
    return result;
}

Qt::CheckState checkState(const QModelIndex &index)
{
    return index.data(Qt::CheckStateRole).value<Qt::CheckState>();
}

} // namespace

class TestFileTreeModel : public QObject {
    Q_OBJECT
private slots:
    void foldersFirstAndSingleFolderChainsCollapse()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());

        QCOMPARE(childNames(model), (QStringList{QStringLiteral("art/characters"), QStringLiteral("chapters"),
                                                 QStringLiteral("old-draft.txt"), QStringLiteral("README.md")}));
        const QModelIndex art = model.index(0, 0);
        QVERIFY(art.data(Role::IsFolderRole).toBool());
        QCOMPARE(art.data(Role::FileCountRole).toInt(), 2);
        QCOMPARE(childNames(model, art),
                 (QStringList{QStringLiteral("art/characters/hero.png"), QStringLiteral("art/characters/villain.png")}));
        QCOMPARE(model.index(0, 0, art).data(Qt::DisplayRole).toString(), QStringLiteral("hero.png"));
        QCOMPARE(model.parent(model.index(0, 0, art)), art);
    }

    void deepSingleChainAndNonAsciiNames()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles({change(QStringLiteral("Çizimler/ana karakter/taslaklar/ilk taslak.psd"))});
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.index(0, 0).data(Role::PathRole).toString(), QStringLiteral("Çizimler/ana karakter/taslaklar"));
        QCOMPARE(model.rowCount(model.index(0, 0)), 1);
    }

    void tickingAFolderTicksEverythingInside()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        const QModelIndex chapters = model.index(1, 0);
        QCOMPARE(checkState(chapters), Qt::Checked);

        QSignalSpy countChanged(&model, &FileTreeModel::checkedCountChanged);
        QVERIFY(model.setData(chapters, Qt::Unchecked, Qt::CheckStateRole));
        QCOMPARE(countChanged.size(), 1);
        QCOMPARE(checkState(chapters), Qt::Unchecked);
        QCOMPARE(checkState(model.index(0, 0, chapters)), Qt::Unchecked);
        QCOMPARE(model.checkedCount(), 4);

        // One file back on: the folder shows a partial tick; clicking it again ticks everything.
        QVERIFY(model.setData(model.index(0, 0, chapters), Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(checkState(chapters), Qt::PartiallyChecked);
        QVERIFY(model.setData(chapters, Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(checkState(chapters), Qt::Checked);
        QCOMPARE(model.checkedCount(), 6);
    }

    void checkedFilesAndSelectAll()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        model.setData(model.index(0, 0), Qt::Unchecked, Qt::CheckStateRole); // art/characters
        QCOMPARE(paths(model.checkedFiles()),
                 (QStringList{QStringLiteral("README.md"), QStringLiteral("chapters/chapter-1.txt"),
                              QStringLiteral("chapters/chapter-2.txt"), QStringLiteral("old-draft.txt")}));
        model.setAllChecked(false);
        QCOMPARE(model.checkedCount(), 0);
        model.setAllChecked(true);
        QCOMPARE(model.checkedCount(), 6);
    }

    void choicesSurviveRefreshesAndVanishedFilesAreForgotten()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        model.setData(model.indexForPath(QStringLiteral("README.md")), Qt::Unchecked, Qt::CheckStateRole);

        QList<FileChange> more = sampleFiles();
        more.append(change(QStringLiteral("chapters/chapter-3.txt"), ChangeKind::New));
        model.setFiles(more);
        QCOMPARE(model.checkedCount(), 6);
        QCOMPARE(checkState(model.indexForPath(QStringLiteral("README.md"))), Qt::Unchecked);

        model.setFiles({change(QStringLiteral("old-draft.txt"))});
        model.setFiles(sampleFiles());
        QCOMPARE(checkState(model.indexForPath(QStringLiteral("README.md"))), Qt::Checked);
    }

    void sameFilesUpdateInPlace()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QList<FileChange> changed = sampleFiles();
        changed[1].kind = ChangeKind::Deleted; // README.md
        model.setFiles(changed);
        QCOMPARE(reset.size(), 0);
        QCOMPARE(model.indexForPath(QStringLiteral("README.md")).data(Role::KindRole).toInt(), int(ChangeKind::Deleted));
    }

    void lookupsByPath()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        const QModelIndex villain = model.indexForPath(QStringLiteral("art/characters/villain.png"));
        QVERIFY(villain.isValid());
        QCOMPARE(model.fileAt(villain)->kind, ChangeKind::New);
        QVERIFY(!model.fileAt(model.index(0, 0)));
        QVERIFY(!model.indexForPath(QStringLiteral("art/characters")).isValid()); // folders aren't files
        QCOMPARE(paths(model.filesUnder(model.index(1, 0))),
                 (QStringList{QStringLiteral("chapters/chapter-1.txt"), QStringLiteral("chapters/chapter-2.txt")}));
        QCOMPARE(model.filesUnder(villain).size(), 1);
    }

    void searchingShowsOnlyMatchingFiles()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        QCOMPARE(model.visibleFileCount(), 6);

        model.setFilter(QStringLiteral("chapter"));
        QCOMPARE(model.visibleFileCount(), 2);
        QCOMPARE(childNames(model), QStringList{QStringLiteral("chapters")});

        // A folder's name matches everything inside it.
        model.setFilter(QStringLiteral("ART/"));
        QCOMPARE(model.visibleFileCount(), 2);

        // Hiding a file never unticks it: the search box changes what is on screen, nothing else.
        model.setFilter(QStringLiteral("chapter"));
        model.setAllChecked(false);
        QCOMPARE(model.checkedCount(), 4);
        model.setFilter(QString());
        QCOMPARE(model.visibleFileCount(), 6);
        QCOMPARE(model.checkedCount(), 4);

        model.setAllChecked(true);
        QCOMPARE(model.checkedCount(), 6);
    }

    void groupingChangesTheShapeNotTheFiles()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());

        // One row per file, whole path on each.
        model.setGrouping(FileTreeModel::Grouping::Flat);
        QCOMPARE(model.rowCount(), 6);
        QVERIFY(!model.index(0, 0).data(Role::IsFolderRole).toBool());
        QVERIFY(model.indexForPath(QStringLiteral("art/characters/hero.png")).isValid());

        // Headings for the kinds that have something in them, and only those.
        model.setGrouping(FileTreeModel::Grouping::ByChange);
        QCOMPARE(model.rowCount(), 3); // New, Edited, Deleted -- nothing renamed or conflicted here
        const QModelIndex firstGroup = model.index(0, 0);
        QVERIFY(firstGroup.data(Role::IsFolderRole).toBool());
        QCOMPARE(firstGroup.data(Role::FileCountRole).toInt(), 1); // the one new file
        QVERIFY(model.indexForPath(QStringLiteral("old-draft.txt")).isValid());

        // The files themselves never changed, whatever shape they are shown in.
        QCOMPARE(model.files().size(), 6);
        QCOMPARE(model.checkedCount(), 6);
    }

    void storedSeparatelyIsReportedPerFile()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        model.setStoredSeparately({QStringLiteral("art/characters/hero.png")});
        QVERIFY(model.indexForPath(QStringLiteral("art/characters/hero.png"))
                    .data(Role::StoredSeparatelyRole).toBool());
        QVERIFY(!model.indexForPath(QStringLiteral("README.md")).data(Role::StoredSeparatelyRole).toBool());
    }

    void filesSomebodyElseReservedCannotBeTicked()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        QSignalSpy countChanged(&model, &FileTreeModel::checkedCountChanged);
        model.setLocks({{QStringLiteral("art/characters/hero.png"), QStringLiteral("Ada")},
                        {QStringLiteral("README.md"), QStringLiteral("Me")}},
                       {QStringLiteral("README.md")});
        QCOMPARE(countChanged.size(), 1);
        QVERIFY(model.hasLocks());

        const QModelIndex hero = model.indexForPath(QStringLiteral("art/characters/hero.png"));
        QVERIFY(!model.isTickable(QStringLiteral("art/characters/hero.png")));
        QVERIFY(model.isTickable(QStringLiteral("README.md")));
        QVERIFY(!hero.data(Role::TickableRole).toBool());
        QVERIFY(!model.flags(hero).testFlag(Qt::ItemIsUserCheckable));
        QCOMPARE(checkState(hero), Qt::Unchecked);
        QVERIFY(!model.setData(hero, Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(model.checkedCount(), 5);
        QVERIFY(!paths(model.checkedFiles()).contains(QStringLiteral("art/characters/hero.png")));

        // The folder counts only what can be ticked: its other file ticked reads as fully ticked.
        const QModelIndex art = model.index(0, 0);
        QCOMPARE(checkState(art), Qt::Checked);
        model.setAllChecked(true);
        QCOMPARE(model.checkedCount(), 5);
        // "Everything ticked" means everything that can be: the tick-all toggle then unticks.
        QCOMPARE(model.tickableCount(), 5);
        QVERIFY(!(model.checkedCount() < model.tickableCount()));

        model.setLocks({}, {});
        QCOMPARE(model.tickableCount(), 6);
        QVERIFY(model.isTickable(QStringLiteral("art/characters/hero.png")));
        QCOMPARE(model.checkedCount(), 6);
    }

    void sizesAreReportedPerFile()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        QVERIFY(!model.hasSizes());
        model.setSizes({{QStringLiteral("README.md"), 4096}});
        QVERIFY(model.hasSizes());
        QCOMPARE(model.indexForPath(QStringLiteral("README.md")).data(Role::SizeRole).toLongLong(), 4096);
        QVERIFY(!model.indexForPath(QStringLiteral("old-draft.txt")).data(Role::SizeRole).isValid());
        QVERIFY(!model.index(0, 0).data(Role::SizeRole).isValid());
    }

    void readOnlyTreeHasNoCheckboxes()
    {
        FileTreeModel model(false);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        const QModelIndex first = model.index(0, 0);
        QVERIFY(!first.data(Qt::CheckStateRole).isValid());
        QVERIFY(!model.flags(first).testFlag(Qt::ItemIsUserCheckable));
        QVERIFY(!model.setData(first, Qt::Unchecked, Qt::CheckStateRole));
    }
};

QTEST_GUILESS_MAIN(TestFileTreeModel)
#include "tst_filetreemodel.moc"
