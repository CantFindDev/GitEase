#include "core/i18n/Localization.h"
#include "ui/ThemeController.h"
#include "ui/components/Inputs.h"
#include "ui/dialogs/LineUpDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QPushButton>
#include <QTest>

using namespace gitease;

/// The window that lines versions up (docs/03): the current version is always on, at least one
/// other is needed, and the button says how many. Saved as a picture with GITEASE_SHOTS.
class TestLineUpDialog : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        core::Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
        m_theme = std::make_unique<ui::ThemeController>(QString());
        m_theme->apply(app::ThemeMode::Dark);
    }

    void currentIsAlwaysOnAndOneMoreIsNeeded()
    {
        QList<core::VersionInfo> versions(3);
        versions[0].name = QStringLiteral("art");
        versions[0].notInCurrent = 3;
        versions[1].name = QStringLiteral("main");
        versions[1].isCurrent = true;
        versions[2].name = QStringLiteral("dev");
        versions[2].onlyOnline = true;
        ui::LineUpDialog dialog(versions, QStringLiteral("main"), {QStringLiteral("art")}, true);
        dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.show();
        QTest::qWait(50);
        QCOMPARE(dialog.chosen(), QStringList({QStringLiteral("main"), QStringLiteral("art")}));

        const QList<ui::Switch *> switches = dialog.findChildren<ui::Switch *>();
        QCOMPARE(switches.size(), 3);
        QPushButton *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        QVERIFY(ok->isEnabled());
        QCOMPARE(ok->text(), QStringLiteral("Line up 2 versions"));
        for (ui::Switch *toggle : switches) {
            if (toggle->isEnabled())
                toggle->setChecked(false);
        }
        QCOMPARE(dialog.chosen(), QStringList({QStringLiteral("main")}));
        QVERIFY(!ok->isEnabled());
        for (ui::Switch *toggle : switches)
            toggle->setChecked(true);
        QCOMPARE(dialog.chosen().size(), 3);
        QCOMPARE(ok->text(), QStringLiteral("Line up 3 versions"));

        const QString shots = qEnvironmentVariable("GITEASE_SHOTS");
        if (!shots.isEmpty())
            dialog.grab().save(QDir(shots).filePath(QStringLiteral("line-up.png")));
    }

private:
    std::unique_ptr<ui::ThemeController> m_theme;
};

QTEST_MAIN(TestLineUpDialog)
#include "tst_lineupdialog.moc"
