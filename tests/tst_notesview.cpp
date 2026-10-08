#include "core/i18n/Localization.h"
#include "core/service/GitService.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"
#include "ui/ThemeController.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/views/NotesView.h"

#include <QListView>
#include <QPushButton>
#include <QTest>

using namespace gitease;
using namespace gitease::core;

/// The Notes screen (docs/06): every note, or one snapshot's on their own with the way back.
class TestNotesView : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
        m_theme = std::make_unique<ui::ThemeController>(QString());
        m_theme->apply(app::ThemeMode::Dark);
        m_platform = platform::createPlatform();
    }

    void oneSnapshotsNotesOnTheirOwn()
    {
        test::TempRepo repo(QStringLiteral("notlar"));
        QVERIFY(repo.isValid());
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        ui::NotesView view(service);
        view.resize(800, 600);
        view.setAttribute(Qt::WA_DontShowOnScreen);
        view.show();

        const auto note = [](const QString &snapshot, const QString &text) {
            Note one;
            one.snapshotId = snapshot;
            one.author = QStringLiteral("Ada");
            one.userId = QStringLiteral("ada");
            one.text = text;
            one.when = QDateTime::currentDateTime();
            return one;
        };
        Snapshot first;
        first.id = QStringLiteral("aaa");
        first.subject = QStringLiteral("First");
        Snapshot second;
        second.id = QStringLiteral("bbb");
        second.subject = QStringLiteral("Second");
        view.setGroups({{second, Qt::blue, {note(QStringLiteral("bbb"), QStringLiteral("one")), note(QStringLiteral("bbb"), QStringLiteral("two"))}},
                        {first, Qt::blue, {note(QStringLiteral("aaa"), QStringLiteral("three"))}}},
                       {});
        auto *list = view.findChild<QListView *>();
        QVERIFY(list);
        const int all = list->model()->rowCount(); // two headings and three notes
        QCOMPARE(all, 5);

        view.showSnapshotNotes(QStringLiteral("bbb"));
        QCOMPARE(list->model()->rowCount(), 3);
        QPushButton *showAll = nullptr;
        for (QPushButton *button : view.findChildren<QPushButton *>()) {
            if (button->text() == Localization::instance().text(QStringLiteral("notes.showAll")))
                showAll = button;
        }
        QVERIFY(showAll && showAll->isVisible());
        // New notes keep the choice; the way back shows them all.
        view.setGroups({{second, Qt::blue, {note(QStringLiteral("bbb"), QStringLiteral("one"))}},
                        {first, Qt::blue, {note(QStringLiteral("aaa"), QStringLiteral("three"))}}},
                       {});
        QCOMPARE(list->model()->rowCount(), 2);
        showAll->click();
        QCOMPARE(list->model()->rowCount(), 4);
        QVERIFY(!showAll->isVisible());
    }

private:
    std::unique_ptr<ui::ThemeController> m_theme;
    std::unique_ptr<platform::IPlatform> m_platform;
};

QTEST_MAIN(TestNotesView)
#include "tst_notesview.moc"
