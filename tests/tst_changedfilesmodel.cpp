#include "core/model/ChangedFilesModel.h"

#include <QSignalSpy>
#include <QTest>

using namespace gitease::core;

namespace {

FileChange change(const QString &path, ChangeKind kind = ChangeKind::Modified)
{
    return {path, {}, kind, '.', 'M'};
}

QStringList paths(const QList<FileChange> &files)
{
    QStringList result;
    for (const FileChange &file : files)
        result.append(file.path);
    return result;
}

} // namespace

class TestChangedFilesModel : public QObject {
    Q_OBJECT
private slots:
    void everythingCheckedByDefaultAndSorted()
    {
        ChangedFilesModel model;
        model.setFiles({change(QStringLiteral("b.txt")), change(QStringLiteral("A.txt")), change(QStringLiteral("çizim.png"))});
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.checkedCount(), 3);
        QCOMPARE(paths(model.checkedFiles()),
                 (QStringList{QStringLiteral("A.txt"), QStringLiteral("b.txt"), QStringLiteral("çizim.png")}));
        QCOMPARE(model.index(0).data(Qt::CheckStateRole).value<Qt::CheckState>(), Qt::Checked);
        QVERIFY(model.flags(model.index(0)).testFlag(Qt::ItemIsUserCheckable));
    }

    void uncheckingSurvivesRefresh()
    {
        ChangedFilesModel model;
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt"))});
        QSignalSpy countChanged(&model, &ChangedFilesModel::checkedCountChanged);
        QVERIFY(model.setData(model.index(1), Qt::Unchecked, Qt::CheckStateRole));
        QCOMPARE(countChanged.size(), 1);
        QCOMPARE(model.checkedCount(), 1);

        // A refresh that adds a file keeps b unchecked and checks the newcomer.
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt")), change(QStringLiteral("c.txt"))});
        QCOMPARE(paths(model.checkedFiles()), (QStringList{QStringLiteral("a.txt"), QStringLiteral("c.txt")}));
    }

    void choicesForVanishedFilesAreForgotten()
    {
        ChangedFilesModel model;
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt"))});
        model.setData(model.index(1), Qt::Unchecked, Qt::CheckStateRole);
        model.setFiles({change(QStringLiteral("a.txt"))});      // b saved elsewhere / reverted
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt"))}); // b changed again
        QCOMPARE(model.checkedCount(), 2);
    }

    void sameFilesUpdateInPlaceWithoutReset()
    {
        ChangedFilesModel model;
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt"))});
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setFiles({change(QStringLiteral("a.txt"), ChangeKind::Deleted), change(QStringLiteral("b.txt"))});
        QCOMPARE(reset.size(), 0);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(model.index(0).data(ChangedFilesModel::KindRole).toInt(), int(ChangeKind::Deleted));
    }

    void checkAllAndNone()
    {
        ChangedFilesModel model;
        model.setFiles({change(QStringLiteral("a.txt")), change(QStringLiteral("b.txt"))});
        model.setAllChecked(false);
        QCOMPARE(model.checkedCount(), 0);
        QVERIFY(model.checkedFiles().isEmpty());
        model.setAllChecked(true);
        QCOMPARE(model.checkedCount(), 2);
    }
};

QTEST_GUILESS_MAIN(TestChangedFilesModel)
#include "tst_changedfilesmodel.moc"
