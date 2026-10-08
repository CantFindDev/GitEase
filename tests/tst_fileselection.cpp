#include "app/settings/AppSettings.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/TempRepo.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/shell/RailNav.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/views/ChangesView.h"
#include "ui/views/ProjectFilesView.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

using namespace gitease;
using namespace gitease::core;

/// Picking several files with Ctrl (Cmd on macOS) and Shift in Changed files and the File tree, on the
/// real project page, and the pick surviving a refresh.
class TestFileSelection : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        core::Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
    }

    void severalFilesStayPicked()
    {
        test::TempRepo repo(QStringLiteral("seçim"));
        QVERIFY(repo.isValid());
        for (int i = 0; i < 6; ++i)
            repo.writeFile(QStringLiteral("file%1.txt").arg(i), "first\n");
        repo.commitAll(QStringLiteral("First"));
        for (int i = 0; i < 6; ++i)
            repo.writeFile(QStringLiteral("file%1.txt").arg(i), "changed\n");

        QTemporaryDir dir;
        QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        app::AppSettings settings(raw);
        auto platform = platform::createPlatform();
        core::QtHttpClient http(QStringLiteral("GitEase-test"));
        ui::Connections connections(*platform, settings, http);
        QObject helpers; // gone before the settings they read, unlike the application object
        ui::PresenceTracker::install(settings, &helpers);
        ui::Profile::install(settings, connections, &helpers);
        GitService service(GitExecutable{test::TempRepo::gitPath(), platform.get()});
        ui::RepositoryPage page(service, *platform, connections.gitHub(), settings);
        page.resize(1400, 900);
        page.setAttribute(Qt::WA_DontShowOnScreen);
        page.show();
        service.openRepository(repo.root());

        auto *changes = page.findChild<ui::ChangesView *>();
        QVERIFY(changes);
        QTreeView *list = fileList(changes);
        QVERIFY(list);
        QTRY_VERIFY_WITH_TIMEOUT(rowFor(list, QStringLiteral("file5.txt")).isValid(), 20000);
        QTest::qWait(500);
        pickWithKeys(list);
        QCOMPARE(pickedPaths(list).join(QLatin1Char(' ')), QStringLiteral("file1.txt file3.txt file4.txt file5.txt"));

        service.refreshStatus();
        QTest::qWait(1500);
        QCOMPARE(pickedPaths(list).size(), 4);

        // A file that isn't changed any more leaves the list: the rest stay picked (this used to read
        // rows that were already gone).
        repo.writeFile(QStringLiteral("file0.txt"), "first\n");
        service.refreshStatus();
        QTRY_VERIFY_WITH_TIMEOUT(!rowFor(list, QStringLiteral("file0.txt")).isValid(), 20000);
        QTest::qWait(500);
        QCOMPARE(pickedPaths(list).join(QLatin1Char(' ')), QStringLiteral("file1.txt file3.txt file4.txt file5.txt"));

        auto *nav = page.findChild<ui::RailNav *>();
        QVERIFY(nav);
        nav->setCurrentIndex(5); // File tree
        auto *files = page.findChild<ui::ProjectFilesView *>();
        QVERIFY(files);
        QTreeView *tree = fileList(files);
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(rowFor(tree, QStringLiteral("file5.txt")).isValid(), 20000);
        QTest::qWait(500);
        pickWithKeys(tree);
        QCOMPARE(pickedPaths(tree).size(), 4);
    }

private:
    /// Clicks file1, Ctrl-clicks file3, Shift-clicks file5: file1, file3, file4, file5.
    static void pickWithKeys(QTreeView *list)
    {
        const auto click = [list](const QString &path, Qt::KeyboardModifiers keys) {
            const QModelIndex index = rowFor(list, path);
            QVERIFY(index.isValid());
            list->scrollTo(index);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, keys, list->visualRect(index).center());
            QTest::qWait(100);
        };
        click(QStringLiteral("file1.txt"), Qt::NoModifier);
        click(QStringLiteral("file3.txt"), Qt::ControlModifier);
        click(QStringLiteral("file5.txt"), Qt::ShiftModifier);
        QTest::qWait(500);
    }

    /// The tree of files in `view` (the one showing a FileTreeModel, or failing that the first).
    static QTreeView *fileList(QWidget *view)
    {
        const QList<QTreeView *> trees = view->findChildren<QTreeView *>();
        for (QTreeView *tree : trees) {
            if (tree->isVisible() && tree->model() && tree->model()->rowCount() > 0)
                return tree;
        }
        return trees.isEmpty() ? nullptr : trees.first();
    }

    static QModelIndex rowFor(QTreeView *list, const QString &path, const QModelIndex &parent = {})
    {
        QAbstractItemModel *model = list->model();
        if (!model)
            return {};
        for (int row = 0; row < model->rowCount(parent); ++row) {
            const QModelIndex index = model->index(row, 0, parent);
            if (index.data(FileTreeModel::PathRole).toString() == path || index.data(Qt::DisplayRole).toString() == path)
                return index;
            if (const QModelIndex inside = rowFor(list, path, index); inside.isValid())
                return inside;
        }
        return {};
    }

    static QStringList pickedPaths(QTreeView *list)
    {
        QStringList paths;
        for (const QModelIndex &index : list->selectionModel()->selectedRows()) {
            const QString path = index.data(FileTreeModel::PathRole).toString();
            paths.append(path.isEmpty() ? index.data(Qt::DisplayRole).toString() : path);
        }
        paths.sort();
        return paths;
    }
};

QTEST_MAIN(TestFileSelection)
#include "tst_fileselection.moc"
