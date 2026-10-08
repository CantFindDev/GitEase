#include "core/i18n/Localization.h"
#include "ui/ThemeController.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/views/ManualView.h"

#include <QDir>
#include <QTest>
#include <QTextBrowser>
#include <QTreeWidget>

using namespace gitease;

/// Help → Documentation drawn off the screen: the first page opens, links and the list move between pages.
/// Saved as pictures with GITEASE_SHOTS.
class TestManualView : public QObject {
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

    void pagesAndLinks()
    {
        ui::ManualView view;
        view.resize(1100, 720);
        view.setAttribute(Qt::WA_DontShowOnScreen);
        view.show();
        QTest::qWait(50);
        QCOMPARE(view.currentTopic(), QStringLiteral("start/welcome"));
        auto *page = view.findChild<QTextBrowser *>();
        QVERIFY(page->toPlainText().contains(QStringLiteral("snapshot")));

        // A link inside a page opens that page.
        emit page->anchorClicked(QUrl(QStringLiteral("topic:team/sync")));
        QCOMPARE(view.currentTopic(), QStringLiteral("team/sync"));
        QVERIFY(view.findChild<QTreeWidget *>()->currentItem());
        QVERIFY(!view.showTopic(QStringLiteral("nope/nothing")));

        const QString shots = qEnvironmentVariable("GITEASE_SHOTS");
        if (!shots.isEmpty()) {
            view.showTopic(QStringLiteral("actions/what-is-an-action"));
            QTest::qWait(50);
            view.grab().save(QDir(shots).filePath(QStringLiteral("manual.png")));
            view.showTopic(QStringLiteral("start/the-window"));
            QTest::qWait(100);
            view.grab().save(QDir(shots).filePath(QStringLiteral("manual-picture.png")));
            view.showTopic(QStringLiteral("start/shortcuts"));
            QTest::qWait(50);
            view.grab().save(QDir(shots).filePath(QStringLiteral("manual-table.png")));
        }
    }

private:
    std::unique_ptr<ui::ThemeController> m_theme;
};

QTEST_MAIN(TestManualView)
#include "tst_manualview.moc"
