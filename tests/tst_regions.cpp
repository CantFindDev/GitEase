#include "app/settings/AppSettings.h"
#include "ui/components/RegionSplit.h"

#include <QLabel>
#include <QSettings>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease;
using namespace gitease::core;
using gitease::ui::RegionLayouts;
using gitease::ui::RegionSplit;

/// A screen's two regions: the movable one goes to each of the four sides and nowhere else, the
/// choice is remembered, reaches the same screen in other projects, and Reset puts it back.
class TestRegions : public QObject
{
    Q_OBJECT

private slots:
    void theViewerMovesToEverySideAndIsRemembered();
    void otherProjectsFollowAndResetPutsItBack();
    void thePinnedViewerResizesAfterFloating();
    void thePinnedViewerFloatsWhileTheScreenIsTooNarrow();

private:
    /// The splitter inside `split` and the widget it shows first.
    static QSplitter *splitterOf(RegionSplit &split) { return split.findChild<QSplitter *>(); }
};

void TestRegions::theViewerMovesToEverySideAndIsRemembered()
{
    RegionLayouts::instance().setViewerPinned(true); // the viewer floats by default; this moves the pinned one
    QTemporaryDir dir;
    QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    app::AppSettings settings(raw);
    auto *fixed = new QLabel(QStringLiteral("files"));
    auto *viewer = new QLabel(QStringLiteral("viewer"));
    RegionSplit split(QStringLiteral("changes"), fixed, viewer, QStringLiteral("Content Viewer"), settings);
    split.resize(800, 600);
    QCOMPARE(split.slot(), RegionSlot::Right);
    QCOMPARE(splitterOf(split)->count(), 2);

    for (RegionSlot slot : {RegionSlot::Bottom, RegionSlot::Left, RegionSlot::Top, RegionSlot::Right}) {
        split.moveTo(slot);
        QSplitter *splitter = splitterOf(split);
        QCOMPARE(splitter->count(), 2);
        QCOMPARE(splitter->orientation(), isSideBySide(slot) ? Qt::Horizontal : Qt::Vertical);
        QCOMPARE(splitter->widget(movableComesFirst(slot) ? 1 : 0), fixed);
        QVERIFY(splitter->widget(movableComesFirst(slot) ? 0 : 1)->isAncestorOf(viewer));
        QCOMPARE(readArrangement(settings.regionArrangement(QStringLiteral("changes"))).slot, slot);
    }

    split.moveTo(RegionSlot::Bottom);
    RegionSplit again(QStringLiteral("changes"), new QLabel, new QLabel, QStringLiteral("Content Viewer"), settings);
    QCOMPARE(again.slot(), RegionSlot::Bottom);
}

void TestRegions::otherProjectsFollowAndResetPutsItBack()
{
    QTemporaryDir dir;
    QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    app::AppSettings settings(raw);
    RegionSplit first(QStringLiteral("history"), new QLabel, new QLabel, QStringLiteral("Content Viewer"), settings);
    RegionSplit second(QStringLiteral("history"), new QLabel, new QLabel, QStringLiteral("Content Viewer"), settings);
    RegionSplit other(QStringLiteral("files"), new QLabel, new QLabel, QStringLiteral("Content Viewer"), settings);

    first.moveTo(RegionSlot::Left);
    QCOMPARE(second.slot(), RegionSlot::Left);
    QCOMPARE(other.slot(), RegionSlot::Right);

    emit RegionLayouts::instance().placeAll(RegionSlot::Bottom);
    QCOMPARE(first.slot(), RegionSlot::Bottom);
    QCOMPARE(other.slot(), RegionSlot::Bottom);

    settings.forgetRegionArrangements();
    emit RegionLayouts::instance().resetAll();
    QCOMPARE(first.slot(), RegionSlot::Right);
    QCOMPARE(second.slot(), RegionSlot::Right);
    QVERIFY(settings.regionArrangement(QStringLiteral("history")).isEmpty());
}

void TestRegions::thePinnedViewerFloatsWhileTheScreenIsTooNarrow()
{
    QTemporaryDir dir;
    QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    app::AppSettings settings(raw);
    auto *viewer = new QLabel(QStringLiteral("viewer"));
    RegionSplit split(QStringLiteral("changes"), new QLabel(QStringLiteral("files")), viewer, QStringLiteral("Content Viewer"), settings);
    split.resize(1000, 600);
    split.show();
    QVERIFY(QTest::qWaitForWindowExposed(&split));
    QSplitter *splitter = splitterOf(split);
    QCOMPARE(splitter->count(), 2);

    split.resize(500, 600);
    QTRY_COMPARE(splitter->count(), 1);
    QVERIFY(!viewer->isVisible());
    split.reveal();
    QVERIFY(viewer->isVisible());

    split.resize(1000, 600);
    QTRY_COMPARE(splitter->count(), 2);
    QVERIFY(viewer->isVisible());

    split.resize(500, 600);
    QTRY_COMPARE(splitter->count(), 1);
    split.moveTo(RegionSlot::Bottom);
    QCOMPARE(splitter->count(), 2);
}

void TestRegions::thePinnedViewerResizesAfterFloating()
{
    QTemporaryDir dir;
    QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
    app::AppSettings settings(raw);
    RegionSplit split(QStringLiteral("history"), new QLabel(QStringLiteral("files")), new QLabel(QStringLiteral("viewer")),
                      QStringLiteral("Content Viewer"), settings);
    split.resize(1000, 600);
    split.show();
    QVERIFY(QTest::qWaitForWindowExposed(&split));
    split.moveTo(RegionSlot::Left);
    RegionLayouts::instance().setViewerPinned(false);
    QTest::qWait(50);
    RegionLayouts::instance().setViewerPinned(true);
    QTest::qWait(50);

    QSplitter *splitter = splitterOf(split);
    QCOMPARE(splitter->count(), 2);
    const QList<int> before = splitter->sizes();
    QSplitterHandle *handle = splitter->handle(1);
    const QPoint grip = handle->rect().center();
    QTest::mousePress(handle, Qt::LeftButton, {}, grip);
    QMouseEvent move(QEvent::MouseMove, QPointF(grip + QPoint(120, 0)), handle->mapToGlobal(QPointF(grip + QPoint(120, 0))),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(handle, &move);
    QTest::mouseRelease(handle, Qt::LeftButton, {}, grip + QPoint(120, 0));
    qInfo() << "before" << before << "after" << splitter->sizes() << "min" << splitter->widget(0)->minimumSizeHint()
            << splitter->widget(0)->minimumWidth() << splitter->widget(0)->maximumWidth() << splitter->widget(1)->maximumWidth();
    QVERIFY(splitter->sizes() != before);
}

QTEST_MAIN(TestRegions)
#include "tst_regions.moc"
