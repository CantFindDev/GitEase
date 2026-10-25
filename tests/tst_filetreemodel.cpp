#include "core/model/FileTreeModel.h"
#include "core/model/Selection.h"

#include <QAbstractItemModelTester>
#include <QElapsedTimer>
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

    void aMetaFileSitsUnderItsAsset()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles({change(QStringLiteral("Assets/hero.png")), change(QStringLiteral("Assets/hero.png.meta")),
                        change(QStringLiteral("Assets/lonely.mat.meta"))});
        const QModelIndex assets = model.index(0, 0);
        QCOMPARE(model.rowCount(assets), 2); // hero.png (with its .meta inside) and the .meta with no asset listed
        const QModelIndex hero = model.indexForPath(QStringLiteral("Assets/hero.png"));
        QCOMPARE(model.rowCount(hero), 1);
        QCOMPARE(model.indexForPath(QStringLiteral("Assets/hero.png.meta")).parent(), hero);
        QCOMPARE(model.filesUnder(hero).size(), 2);

        QVERIFY(model.setData(hero, Qt::Unchecked, Qt::CheckStateRole)); // the asset and its .meta go together
        QCOMPARE(model.checkedCount(), 1);
        QCOMPARE(model.checkedFiles().constFirst().path, QStringLiteral("Assets/lonely.mat.meta"));

        model.setGrouping(FileTreeModel::Grouping::Flat);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.rowCount(model.indexForPath(QStringLiteral("Assets/hero.png"))), 1);
    }

    void anFmodProjectIsOneRow()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        const QString event = QStringLiteral("Audio/Game/Metadata/Event/{040b1306-39d4-4bec-9338-12d5ef1e5c49}.xml");
        const QString bank = QStringLiteral("Audio/Game/Metadata/Bank/{12451a63-acad-49c9-9d14-b3936e7ca75d}.xml");
        model.setFiles({change(event), change(bank), change(QStringLiteral("Audio/Game/Metadata/Workspace.xml")),
                        change(QStringLiteral("Audio/Game/Game.fspro")), change(QStringLiteral("Audio/Game/Assets/step.wav"))});

        // "Audio/Game" holds the project's row and its Assets folder; nothing of Metadata shows on its own.
        const QModelIndex game = model.index(0, 0);
        QCOMPARE(game.data(Role::PathRole).toString(), QStringLiteral("Audio/Game"));
        QCOMPARE(childNames(model, game), (QStringList{QStringLiteral("Audio/Game/Assets"), QStringLiteral("Audio/Game/Metadata")}));
        const QModelIndex fmod = model.indexForPath(event);
        QCOMPARE(fmod.data(Role::PathRole).toString(), QStringLiteral("Audio/Game/Metadata"));
        QVERIFY(fmod.data(Role::FmodProjectRole).toBool());
        QCOMPARE(model.rowCount(fmod), 0);
        QCOMPARE(model.indexForPath(QStringLiteral("Audio/Game/Game.fspro")), fmod);
        QCOMPARE(model.filesUnder(fmod).size(), 4);

        QVERIFY(model.setData(fmod, Qt::Unchecked, Qt::CheckStateRole)); // the whole project goes together
        QCOMPARE(model.checkedCount(), 1);
        QCOMPARE(model.checkedFiles().constFirst().path, QStringLiteral("Audio/Game/Assets/step.wav"));

        // The flat list and the grouped ones hold the project as one row too.
        for (const auto grouping : {FileTreeModel::Grouping::Flat, FileTreeModel::Grouping::ByChange, FileTreeModel::Grouping::BySize}) {
            model.setGrouping(grouping);
            const QModelIndex row = model.indexForPath(event);
            QVERIFY(row.isValid());
            QVERIFY(row.data(Role::FmodProjectRole).toBool());
            QCOMPARE(model.rowCount(row), 0);
            QCOMPARE(model.indexForPath(QStringLiteral("Audio/Game/Game.fspro")), row);
            QCOMPARE(model.filesUnder(row).size(), 4);
            QVERIFY(model.indexForPath(QStringLiteral("Audio/Game/Assets/step.wav")).isValid());
        }
        model.setGrouping(FileTreeModel::Grouping::Folders);

        // A project whose only change is in Metadata keeps its own row under the collapsed folders.
        model.setFiles({change(event)});
        QCOMPARE(model.index(0, 0).data(Role::PathRole).toString(), QStringLiteral("Audio/Game"));
        QVERIFY(model.index(0, 0, model.index(0, 0)).data(Role::FmodProjectRole).toBool());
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

    void anyFileCanBeReservedOnceTheProjectIsOnline()
    {
        FileTreeModel model(false);
        model.setFiles(sampleFiles());
        model.setStoredSeparately({QStringLiteral("art/characters/hero.png")});
        model.setLocks({{QStringLiteral("README.md"), QStringLiteral("Ada")}}, {});
        const QModelIndex hero = model.indexForPath(QStringLiteral("art/characters/hero.png"));
        QVERIFY(!hero.data(Role::ReservableRole).toBool());

        model.setReservingOffered(true);
        QVERIFY(hero.data(Role::ReservableRole).toBool());
        QVERIFY(model.isReservable(QStringLiteral("README.md")));
        QVERIFY(model.isReservable(QStringLiteral("chapters/chapter-1.txt"))); // not a big file: still reservable
        QVERIFY(model.index(0, 0).data(Role::IsFolderRole).toBool());
        QVERIFY(!model.index(0, 0).data(Role::ReservableRole).toBool());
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

    void sortingOrdersFilesAndKeepsFoldersFirst()
    {
        FileTreeModel model(true);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setFiles(sampleFiles());
        model.setSizes({{QStringLiteral("README.md"), 10}, {QStringLiteral("old-draft.txt"), 500}});

        model.setSort(FileTreeModel::SortKey::Name, Qt::DescendingOrder);
        QCOMPARE(childNames(model), (QStringList{QStringLiteral("chapters"), QStringLiteral("art/characters"),
                                                 QStringLiteral("README.md"), QStringLiteral("old-draft.txt")}));

        model.setSort(FileTreeModel::SortKey::Size, Qt::DescendingOrder);
        QCOMPARE(childNames(model), (QStringList{QStringLiteral("art/characters"), QStringLiteral("chapters"),
                                                 QStringLiteral("old-draft.txt"), QStringLiteral("README.md")}));

        // A new size re-sorts by itself while the list is ordered by size.
        model.setSizes({{QStringLiteral("README.md"), 900}, {QStringLiteral("old-draft.txt"), 500}});
        QCOMPARE(childNames(model).mid(2), (QStringList{QStringLiteral("README.md"), QStringLiteral("old-draft.txt")}));
    }

    void aFileStaysChosenWhenTheNextItemHasItToo()
    {
        const QList<FileChange> snapshotFiles{change(QStringLiteral("Art/belly.blend")), change(QStringLiteral("notes.txt"))};
        QCOMPARE(keptFileSelection(QStringLiteral("Art/belly.blend"), snapshotFiles), QStringLiteral("Art/belly.blend"));
        QVERIFY(keptFileSelection(QStringLiteral("Art/head.blend"), snapshotFiles).isEmpty());
        QVERIFY(keptFileSelection(QString(), snapshotFiles).isEmpty());
    }

    void namesSortInNumberOrder()
    {
        FileTreeModel model(false);
        model.setGrouping(FileTreeModel::Grouping::Flat);
        model.setFiles({change(QStringLiteral("Level10.txt")), change(QStringLiteral("level2.txt")), change(QStringLiteral("Level1.txt"))});
        QCOMPARE(childNames(model), (QStringList{QStringLiteral("Level1.txt"), QStringLiteral("level2.txt"), QStringLiteral("Level10.txt")}));
    }

    void sortingByReservationPutsOthersFirstWhenDescending()
    {
        FileTreeModel model(true);
        model.setGrouping(FileTreeModel::Grouping::Flat);
        model.setFiles(sampleFiles());
        model.setLocks({{QStringLiteral("README.md"), QStringLiteral("Ada")},
                        {QStringLiteral("chapters/chapter-2.txt"), QStringLiteral("Me")}},
                       {QStringLiteral("chapters/chapter-2.txt")});
        model.setSort(FileTreeModel::SortKey::Reserved, Qt::DescendingOrder);
        const QStringList names = childNames(model);
        QCOMPARE(names.at(0), QStringLiteral("README.md"));
        QCOMPARE(names.at(1), QStringLiteral("chapters/chapter-2.txt"));
    }

    void sortingKeepsSelectionOnItsFile()
    {
        FileTreeModel model(true);
        model.setGrouping(FileTreeModel::Grouping::Flat);
        model.setFiles(sampleFiles());
        const QPersistentModelIndex readme(model.indexForPath(QStringLiteral("README.md")));
        model.setSort(FileTreeModel::SortKey::Name, Qt::DescendingOrder);
        QVERIFY(readme.isValid());
        QCOMPARE(readme.data(Role::PathRole).toString(), QStringLiteral("README.md"));
        QCOMPARE(QModelIndex(readme), model.indexForPath(QStringLiteral("README.md")));
    }

    void sortingByChangeKeepsTheHeadingsInReadingOrder()
    {
        FileTreeModel model(true);
        model.setGrouping(FileTreeModel::Grouping::ByChange);
        model.setFiles(sampleFiles());
        const QString firstHeading = model.index(0, 0).data(Qt::DisplayRole).toString();
        model.setSort(FileTreeModel::SortKey::Name, Qt::DescendingOrder);
        QCOMPARE(model.index(0, 0).data(Qt::DisplayRole).toString(), firstHeading);
    }

    void aFileAskedToArriveUntickedDoesSoOnce()
    {
        FileTreeModel model(true);
        model.setFiles(sampleFiles());
        model.untickWhenListed(QStringLiteral("hero (copy).png"));
        QList<FileChange> more = sampleFiles();
        more.append(change(QStringLiteral("hero (copy).png"), ChangeKind::New));
        model.setFiles(more);
        QCOMPARE(checkState(model.indexForPath(QStringLiteral("hero (copy).png"))), Qt::Unchecked);
        QCOMPARE(model.checkedCount(), 6);

        // Ticked by hand, it stays ticked through the next refresh.
        model.setData(model.indexForPath(QStringLiteral("hero (copy).png")), Qt::Checked, Qt::CheckStateRole);
        model.setFiles(more);
        QCOMPARE(checkState(model.indexForPath(QStringLiteral("hero (copy).png"))), Qt::Checked);
    }

    void aHundredThousandFilesStayQuick()
    {
        QList<FileChange> files;
        files.reserve(100000);
        for (int i = 0; i < 80000; ++i)
            files.append(change(QStringLiteral("Assets/Level%1/Props/prop_%2.fbx").arg(i % 400).arg(i)));
        for (int i = 0; i < 20000; ++i)
            files.append(change(QStringLiteral("Textures/tex_%1.png").arg(i)));
        FileTreeModel model(false);
        QElapsedTimer timer;
        timer.start();
        model.setFiles(files);
        const qint64 built = timer.restart();
        const QModelIndex found = model.indexForPath(QStringLiteral("Textures/tex_19999.png"));
        model.setSort(FileTreeModel::SortKey::Name, Qt::DescendingOrder);
        const qint64 used = timer.elapsed();
        qInfo("100,000 files: built in %lld ms, found and re-sorted in %lld ms", built, used);
        QVERIFY(found.isValid());
        QCOMPARE(model.visibleFileCount(), 100000);
#ifdef NDEBUG
        const qint64 budget = 1000;
#else
        const qint64 budget = 4000;
#endif
        QVERIFY2(built < budget, qPrintable(QStringLiteral("building took %1 ms").arg(built)));
        QVERIFY2(used < budget, qPrintable(QStringLiteral("finding and sorting took %1 ms").arg(used)));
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
