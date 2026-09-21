#include "core/history/TimelineLayout.h"
#include "core/resources/ResourcePaths.h"
#include "ui/models/TimelineModel.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/GraphView.h"

#include <QElapsedTimer>
#include <QScrollBar>
#include <QImage>
#include <QPainter>
#include <QTest>

using namespace gitease;

// The version graph on a very large history. docs/07 asks for smooth pan and zoom on a
// 50,000-snapshot repository, benchmarked against a generated one, which is what this does: the
// canvas paints only the rows inside the visible rectangle, so the cost of a frame must not grow
// with the number of snapshots behind it.
class TestGraphView : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void paintsOnlyWhatIsOnScreen();
    void selectionAndSearchFollowTheSameRows();

private:
    // A generated history: `count` snapshots on one line, a second version branching off halfway.
    static core::Timeline generated(int count);
    // How long one frame takes to paint into an off-screen picture of `view`'s size.
    static qint64 paintMicroseconds(ui::GraphView &view, int frames);
};

void TestGraphView::initTestCase()
{
    // The real theme, because the canvas asks it for every colour and size it draws with.
    if (core::ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");
    QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
}

core::Timeline TestGraphView::generated(int count)
{
    QList<core::Snapshot> snapshots;
    snapshots.reserve(count);
    const QDateTime start = QDateTime::currentDateTime().addSecs(-qint64(count) * 60);
    QString previousMain;
    QString previousSide;
    const int branchAt = count / 2;
    for (int i = 0; i < count; ++i) {
        core::Snapshot snapshot;
        snapshot.id = QStringLiteral("%1").arg(i, 40, 10, QLatin1Char('0'));
        snapshot.authorName = QStringLiteral("Ada Lovelace");
        snapshot.authorEmail = QStringLiteral("ada@example.com");
        snapshot.when = start.addSecs(qint64(i) * 60);
        snapshot.subject = QStringLiteral("Snapshot number %1").arg(i);
        snapshot.description = snapshot.subject;
        // Every tenth snapshot after the halfway mark belongs to the second version.
        const bool side = i > branchAt && (i % 10) == 0;
        if (side) {
            snapshot.parents = {previousSide.isEmpty() ? previousMain : previousSide};
            previousSide = snapshot.id;
        } else {
            if (!previousMain.isEmpty())
                snapshot.parents = {previousMain};
            previousMain = snapshot.id;
        }
        snapshots.append(snapshot);
    }
    std::reverse(snapshots.begin(), snapshots.end()); // newest first, as git log gives them

    const QList<core::VersionTip> versions{
        {QStringLiteral("main"), previousMain},
        {QStringLiteral("cover-art"), previousSide.isEmpty() ? previousMain : previousSide},
    };
    return core::buildTimeline(snapshots, versions, QStringLiteral("main"), {}, {}, previousMain);
}

qint64 TestGraphView::paintMicroseconds(ui::GraphView &view, int frames)
{
    QImage canvas(view.size(), QImage::Format_ARGB32_Premultiplied);
    const auto paintOnce = [&view, &canvas](int step, int of) {
        // Scrolling somewhere new each frame, so nothing can be cached between them.
        view.verticalScrollBar()->setValue(view.verticalScrollBar()->maximum() * step / std::max(of - 1, 1));
        QPainter painter(&canvas);
        view.render(&painter);
    };
    // The first frames pay for fonts, the theme file and the first glyphs; they are not what
    // scrolling costs.
    for (int i = 0; i < 5; ++i)
        paintOnce(i, 5);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < frames; ++i)
        paintOnce(i, frames);
    return timer.elapsed() * 1000 / frames;
}

void TestGraphView::paintsOnlyWhatIsOnScreen()
{
    ui::GraphView view;
    view.resize(1280, 800);

    const core::Timeline small = generated(200);
    view.setTimeline(small);
    const qint64 smallFrame = paintMicroseconds(view, 20);

    const core::Timeline huge = generated(50000);
    QCOMPARE(huge.rows.size(), 50000);
    QElapsedTimer loading;
    loading.start();
    view.setTimeline(huge);
    const qint64 loadMs = loading.elapsed();
    const qint64 hugeFrame = paintMicroseconds(view, 20);

    qInfo("200 snapshots: %lld us a frame; 50,000: %lld us a frame; loading: %lld ms",
          smallFrame, hugeFrame, loadMs);

    // The claim docs/07 makes is that a frame costs what is on screen and not what is behind it:
    // 250 times the history, within a whisker of the same frame. That is what viewport culling is.
    QVERIFY2(hugeFrame < smallFrame * 3 / 2 + 2000,
             qPrintable(QStringLiteral("50,000 snapshots cost %1 us a frame, 200 cost %2 us")
                            .arg(hugeFrame).arg(smallFrame)));

    // And an absolute budget, so a frame cannot quietly get slower for everyone. 16 ms is the
    // 60 fps frame docs/07 asks for; a debug build paints into a software canvas with checks on
    // every call, so it is allowed three of them.
#ifdef QT_NO_DEBUG
    const qint64 budget = 16000;
#else
    const qint64 budget = 48000;
#endif
    QVERIFY2(hugeFrame < budget,
             qPrintable(QStringLiteral("a frame took %1 us on 50,000 snapshots").arg(hugeFrame)));
    QVERIFY2(loadMs < 2000, qPrintable(QStringLiteral("loading took %1 ms").arg(loadMs)));
}

void TestGraphView::selectionAndSearchFollowTheSameRows()
{
    const core::Timeline timeline = generated(500);
    ui::TimelineModel model;
    model.setTimeline(timeline);
    QCOMPARE(model.rowCount(), 500);
    QCOMPARE(model.totalCount(), 500);

    // Searching hides rows without touching the timeline the canvas draws from.
    model.setFilter(QStringLiteral("number 123"));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.totalCount(), 500);
    const core::TimelineRow *only = model.rowAt(0);
    QVERIFY(only);
    QCOMPARE(only->snapshot.subject, QStringLiteral("Snapshot number 123"));
    // Row numbers outside the model are view rows, so a lookup comes back as one.
    QCOMPARE(model.rowForSnapshot(only->snapshot.id), 0);
    QVERIFY(model.startsNewDay(0));

    model.setFilter(QStringLiteral("Ada"));
    QCOMPARE(model.rowCount(), 500); // the author matches every snapshot

    model.setFilter(QStringLiteral("nothing like this"));
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(!model.rowAt(0));

    model.setFilter(QString());
    QCOMPARE(model.rowCount(), 500);
}

QTEST_MAIN(TestGraphView)
#include "tst_graphview.moc"
