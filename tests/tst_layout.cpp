#include "app/settings/AppSettings.h"
#include "core/layout/RegionArrangement.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease;
using namespace gitease::core;

/// The strict layout: a screen's regions can only be moved to one of four slots, and nothing saved
/// (least of all a layout from the old docking system) can bring back floating or extra panels.
class TestLayout : public QObject
{
    Q_OBJECT

private slots:
    void arrangementsSurviveARoundTrip();
    void anythingElseReadsAsTheDefault();
    void slotsSayHowTheyAreDrawn();
    void theOldDockingLayoutIsForgotten();
    void arrangementsAreRememberedPerScreen();
    void windowsAndTheirTabsAreRemembered();
    void theOldSingleTabListBecomesTheFirstWindow();

private:
    std::unique_ptr<QSettings> freshSettings();
    QTemporaryDir m_dir;
    int m_files = 0;
};

std::unique_ptr<QSettings> TestLayout::freshSettings()
{
    return std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(++m_files)), QSettings::IniFormat);
}

void TestLayout::arrangementsSurviveARoundTrip()
{
    for (RegionSlot slot : {RegionSlot::Right, RegionSlot::Bottom, RegionSlot::Left, RegionSlot::Top}) {
        const RegionArrangement arrangement{slot, {420, 380}};
        QCOMPARE(readArrangement(writeArrangement(arrangement)), arrangement);
    }
    QCOMPARE(readArrangement(writeArrangement({RegionSlot::Top, {}})), (RegionArrangement{RegionSlot::Top, {}}));
}

void TestLayout::anythingElseReadsAsTheDefault()
{
    const RegionArrangement fallback{RegionSlot::Bottom, {}};
    for (const QString &saved : {QString(), QStringLiteral("floating|10,10"), QStringLiteral("tabbed"),
                                 QStringLiteral("right|10,20,30"), QStringLiteral("right|-5,20|x"),
                                 QString::fromLatin1(QByteArray("\x00\x00\x00\xff\x00\x00\x00\x01", 8).toBase64())}) {
        const RegionArrangement read = readArrangement(saved, RegionSlot::Bottom);
        QVERIFY2(read.slot == RegionSlot::Bottom || read.slot == RegionSlot::Right, qPrintable(saved));
        QVERIFY(read.sizes.isEmpty() || read.sizes.size() == 2);
    }
    QCOMPARE(readArrangement(QStringLiteral("floating|10,10"), RegionSlot::Bottom), fallback);
    QCOMPARE(readArrangement(QStringLiteral("right|-5,20"), RegionSlot::Bottom), (RegionArrangement{RegionSlot::Right, {}}));
}

void TestLayout::slotsSayHowTheyAreDrawn()
{
    QVERIFY(isSideBySide(RegionSlot::Right) && isSideBySide(RegionSlot::Left));
    QVERIFY(!isSideBySide(RegionSlot::Top) && !isSideBySide(RegionSlot::Bottom));
    QVERIFY(movableComesFirst(RegionSlot::Left) && movableComesFirst(RegionSlot::Top));
    QVERIFY(!movableComesFirst(RegionSlot::Right) && !movableComesFirst(RegionSlot::Bottom));
}

void TestLayout::theOldDockingLayoutIsForgotten()
{
    auto raw = freshSettings();
    raw->setValue(QStringLiteral("layout/preset"), 2);
    raw->setValue(QStringLiteral("layout/state"), QByteArray("\x00\x00\x00\xff old QMainWindow state with floating docks", 44));
    app::AppSettings settings(*raw);
    settings.forgetOldPanelLayout();
    QVERIFY(!raw->contains(QStringLiteral("layout/preset")));
    QVERIFY(!raw->contains(QStringLiteral("layout/state")));
    QCOMPARE(readArrangement(settings.regionArrangement(QStringLiteral("changes"))), RegionArrangement{});
}

void TestLayout::arrangementsAreRememberedPerScreen()
{
    auto raw = freshSettings();
    app::AppSettings settings(*raw);
    settings.setRegionArrangement(QStringLiteral("changes"), writeArrangement({RegionSlot::Bottom, {300, 200}}));
    QCOMPARE(readArrangement(settings.regionArrangement(QStringLiteral("changes"))), (RegionArrangement{RegionSlot::Bottom, {300, 200}}));
    QVERIFY(settings.regionArrangement(QStringLiteral("history")).isEmpty());
    settings.forgetRegionArrangements();
    QVERIFY(settings.regionArrangement(QStringLiteral("changes")).isEmpty());
}

void TestLayout::windowsAndTheirTabsAreRemembered()
{
    auto raw = freshSettings();
    app::AppSettings settings(*raw);
    QVERIFY(settings.openWindows().isEmpty());
    const QList<app::WindowState> windows{{{QStringLiteral("C:/a"), QStringLiteral("C:/b")}, 1, QByteArray("geo1")},
                                          {{QStringLiteral("C:/c")}, 0, QByteArray("geo2")}};
    settings.setOpenWindows(windows);
    const QList<app::WindowState> read = app::AppSettings(*raw).openWindows();
    QCOMPARE(read.size(), 2);
    QCOMPARE(read.at(0).roots, windows.at(0).roots);
    QCOMPARE(read.at(0).active, 1);
    QCOMPARE(read.at(1).geometry, QByteArray("geo2"));
    settings.setOpenWindows({windows.at(1)});
    QCOMPARE(app::AppSettings(*raw).openWindows().size(), 1);
}

void TestLayout::theOldSingleTabListBecomesTheFirstWindow()
{
    auto raw = freshSettings();
    raw->setValue(QStringLiteral("tabs/open"), QStringList{QStringLiteral("C:/a"), QStringLiteral("C:/b")});
    raw->setValue(QStringLiteral("tabs/active"), 1);
    const QList<app::WindowState> read = app::AppSettings(*raw).openWindows();
    QCOMPARE(read.size(), 1);
    QCOMPARE(read.first().roots, (QStringList{QStringLiteral("C:/a"), QStringLiteral("C:/b")}));
    QCOMPARE(read.first().active, 1);
}

QTEST_GUILESS_MAIN(TestLayout)
#include "tst_layout.moc"
