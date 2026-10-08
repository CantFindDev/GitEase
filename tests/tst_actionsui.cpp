#include "core/actions/Action.h"
#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"
#include "ui/ThemeController.h"
#include "ui/dialogs/ActionEditorDialog.h"
#include "ui/dialogs/RunActionDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/views/ActionsView.h"
#include "ui/widgets/NoticeBar.h"

#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>

using namespace gitease;
using namespace gitease::core;
using test::track;

/// The Actions screen, its editor and the run window (docs/15), drawn off the screen; saved as
/// pictures with GITEASE_SHOTS.
class TestActionsUi : public QObject {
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

    void screenEditorAndRunWindow()
    {
        test::TempRepo repo(QStringLiteral("eylem ekranı"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a\n");
        repo.commitAll(QStringLiteral("First"));
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(repo.root()));

        Action update;
        update.name = QStringLiteral("Get everything and update");
        update.description = QStringLiteral("Morning routine");
        update.steps = {{QStringLiteral("fetch --prune {server}"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("pull --ff-only"), {}, {}, ActionStep::When::IfPreviousWorked, false}};
        Action wipe;
        wipe.name = QStringLiteral("Start over on a version");
        wipe.variables = {{QStringLiteral("target"), ActionVariable::Kind::Choice, QStringLiteral("Which version?"),
                           {QStringLiteral("main"), QStringLiteral("art")}, {}},
                          {QStringLiteral("tagName"), ActionVariable::Kind::Ask, QStringLiteral("Name the mark"), {}, QStringLiteral("before-reset")}};
        wipe.steps = {{QStringLiteral("tag {tagName}"), {}, {}, ActionStep::When::Always, true},
                      {QStringLiteral("reset --hard {target}"), {}, {}, ActionStep::When::Always, false},
                      {QStringLiteral("push {server} HEAD:refs/heads/{item}"), QStringLiteral("versions"), {}, ActionStep::When::Always, false}};
        runOk(service.saveAction(update));
        runOk(service.saveAction(wipe));

        ui::ActionsView view(service);
        view.resize(900, 640);
        view.setAttribute(Qt::WA_DontShowOnScreen);
        view.show();
        QTRY_COMPARE(view.actions().size(), 2);
        QTest::qWait(100);

        const QString shots = qEnvironmentVariable("GITEASE_SHOTS");
        if (!shots.isEmpty())
            view.grab().save(QDir(shots).filePath(QStringLiteral("actions.png")));

        const Action saved = *std::find_if(view.actions().cbegin(), view.actions().cend(),
                                           [](const Action &one) { return one.name.startsWith(QLatin1StringView("Start")); });
        ui::RunActionDialog run(saved);
        run.setAttribute(Qt::WA_DontShowOnScreen);
        run.show();
        QTest::qWait(50);
        QCOMPARE(run.answers().value(QStringLiteral("tagName")), QStringLiteral("before-reset"));
        QCOMPARE(run.answers().value(QStringLiteral("target")), QStringLiteral("main"));
        if (!shots.isEmpty())
            run.grab().save(QDir(shots).filePath(QStringLiteral("action-run.png")));

        // An answer that makes a step riskier turns the window red as it is typed.
        Action renaming;
        renaming.name = QStringLiteral("Rename");
        renaming.variables = {{QStringLiteral("how"), ActionVariable::Kind::Ask, {}, {}, QStringLiteral("-m")}};
        renaming.steps = {{QStringLiteral("branch {how} old new"), {}, {}, ActionStep::When::Always, false}};
        ui::RunActionDialog asking(renaming);
        asking.setAttribute(Qt::WA_DontShowOnScreen);
        asking.show();
        auto *notice = asking.findChild<ui::NoticeBar *>();
        QVERIFY(notice);
        QVERIFY(!notice->isVisible());
        asking.findChild<QLineEdit *>()->setText(QStringLiteral("-M"));
        QVERIFY(notice->isVisible());
        asking.findChild<QLineEdit *>()->setText(QStringLiteral("-m"));
        QVERIFY(!notice->isVisible());

        ui::ActionEditorDialog editor(saved);
        editor.setAttribute(Qt::WA_DontShowOnScreen);
        editor.show();
        QTest::qWait(50);
        QCOMPARE(editor.action().steps.size(), 3);
        if (!shots.isEmpty())
            editor.grab().save(QDir(shots).filePath(QStringLiteral("action-edit.png")));
        // Emptying the name is caught before saving.
        const QList<QLineEdit *> edits = editor.findChildren<QLineEdit *>();
        edits.first()->clear();
        QTest::qWait(20);
        bool saveDisabled = false;
        for (QPushButton *button : editor.findChildren<QPushButton *>())
            saveDisabled = saveDisabled || (button->text() == Localization::instance().text(QStringLiteral("actions.edit.save")) && !button->isEnabled());
        QVERIFY(saveDisabled);
    }

private:
    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    std::unique_ptr<ui::ThemeController> m_theme;
    std::unique_ptr<platform::IPlatform> m_platform;
};

QTEST_MAIN(TestActionsUi)
#include "tst_actionsui.moc"
