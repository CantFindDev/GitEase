#include "core/history/TimelineLayout.h"
#include "core/resources/ResourcePaths.h"
#include "ui/models/TimelineModel.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/GraphView.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QTest>

#include <cmath>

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
    void animatedZoomHoldsThePointerStill_data();
    void animatedZoomHoldsThePointerStill();
    void everyFrameRateDrawsTheSamePath();
    void aFlingSlowsDownAndStops();
    void animationsOffJumpStraightThere();

private:
    /// What one animated zoom cost and how it moved.
    struct ZoomRun {
        qreal zoomAtProbe = 0;
        qreal worstDrift = 0;       ///< farthest the canvas point under the pointer strayed, in pixels
        bool alwaysGrowing = true;  ///< the zoom never stepped backwards between frames
        bool settled = false;
        int frames = 0;
        qint64 meanMicroseconds = 0;
        qint64 worstMicroseconds = 0;
    };
    /// Five wheel notches under one pointer, a frame every 1000/`hz` ms, until the zoom settles.
    /// The zoom is read once more at `probeAt` ms after the first notch.
    static ZoomRun animatedZoom(int rows, int hz, qint64 probeAt);
    /// Where the middle of the view is `probeAt` ms after a fast drag let go, with a frame every
    /// 1000/`hz` ms; `stoppedAfterwards` says whether the fling had ended five seconds later.
    static QPointF flingPosition(int hz, qint64 probeAt, bool *stoppedAfterwards = nullptr);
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
        // Somewhere new each frame, so nothing can be cached between them.
        const QRectF content = view.contentRect();
        view.centreOn(QPointF(content.center().x(), content.top() + content.height() * step / std::max(of - 1, 1)));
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

TestGraphView::ZoomRun TestGraphView::animatedZoom(int rows, int hz, qint64 probeAt)
{
    ui::GraphView view;
    view.resize(1280, 800);
    view.setTimeline(generated(rows));
    qint64 now = 0;
    view.setClock([&now] { return now; });
    const QRectF content = view.contentRect();
    view.centreOn(QPointF(content.center().x(), content.center().y()));
    view.zoomAt(0.3, QPointF(640, 400));
    now += 1000;
    view.advanceFrame();

    const QPointF pointer(420, 310);
    const QPointF held = view.canvasAt(pointer);
    const QList<qint64> notches{0, 17, 33, 50, 67};
    QImage canvas(view.size(), QImage::Format_ARGB32_Premultiplied);
    ZoomRun run;
    qint64 total = 0;
    qreal previous = view.zoom();
    qsizetype nextNotch = 0;
    const qint64 start = now;
    for (int frame = 0; frame < 400; ++frame) {
        const qint64 frameTime = start + qint64(std::llround(frame * 1000.0 / hz));
        while (nextNotch < notches.size() && start + notches[nextNotch] <= frameTime) {
            now = start + notches[nextNotch++];
            view.zoomAt(1.2, pointer);
        }
        now = frameTime;
        view.advanceFrame();
        QElapsedTimer timer;
        timer.start();
        QPainter painter(&canvas);
        view.render(&painter);
        painter.end();
        const qint64 spent = timer.nsecsElapsed() / 1000;
        total += spent;
        run.worstMicroseconds = std::max(run.worstMicroseconds, spent);
        ++run.frames;
        const QPointF drift = (view.canvasAt(pointer) - held) * view.zoom();
        run.worstDrift = std::max(run.worstDrift, std::hypot(drift.x(), drift.y()));
        run.alwaysGrowing = run.alwaysGrowing && view.zoom() >= previous - 1e-9;
        previous = view.zoom();
        if (nextNotch == notches.size() && !view.isMoving()) {
            run.settled = true;
            break;
        }
    }
    run.meanMicroseconds = total / std::max(run.frames, 1);
    now = start + probeAt;
    view.advanceFrame();
    run.zoomAtProbe = view.zoom();
    return run;
}

void TestGraphView::animatedZoomHoldsThePointerStill_data()
{
    QTest::addColumn<int>("hz");
    QTest::newRow("60 Hz") << 60;
    QTest::newRow("120 Hz") << 120;
}

void TestGraphView::animatedZoomHoldsThePointerStill()
{
    QFETCH(int, hz);
    ui::Motion::setEnabled(true);
    const ZoomRun run = animatedZoom(50000, hz, 1000);
    qInfo("%d Hz, 50,000 snapshots: %d frames, %lld us a frame on average, %lld us at worst, drift %.3f px",
          hz, run.frames, run.meanMicroseconds, run.worstMicroseconds, run.worstDrift);

    QVERIFY2(run.settled, "the zoom never came to rest");
    // Five notches 17 ms apart, the zoom's own 180 ms, and the cards fading in once the zoom crossed
    // into them: nothing keeps moving after that.
    QVERIFY2(run.frames * 1000 / hz <= 67 + 180 + 180 + 1000 / hz, qPrintable(QString::number(run.frames)));
    QVERIFY(run.alwaysGrowing);
    QVERIFY2(run.worstDrift < 0.5, qPrintable(QStringLiteral("the pointer's spot moved %1 px").arg(run.worstDrift)));
    QCOMPARE(qRound(run.zoomAtProbe * 1000), qRound(0.3 * std::pow(1.2, 5) * 1000));

    // Every frame of the animation, not only a still one, fits in the time the display gives it. A
    // debug build paints with checks on every call, so it gets the same 48 ms as a still frame.
#ifdef QT_NO_DEBUG
    const qint64 budget = 1000000 / hz;
#else
    const qint64 budget = 48000;
#endif
    QVERIFY2(run.meanMicroseconds < budget,
             qPrintable(QStringLiteral("%1 us a frame against %2").arg(run.meanMicroseconds).arg(budget)));
#ifdef QT_NO_DEBUG
    // The slowest frame (the first, or one where the card pictures move to a new scale) still fits
    // a 60 Hz frame, so a stutter never reaches the screen.
    QVERIFY2(run.worstMicroseconds < 1000000 / 60,
             qPrintable(QStringLiteral("the slowest frame took %1 us").arg(run.worstMicroseconds)));
#endif
}

void TestGraphView::everyFrameRateDrawsTheSamePath()
{
    ui::Motion::setEnabled(true);
    for (const qint64 probe : {40, 90, 150}) {
        const ZoomRun slow = animatedZoom(2000, 60, probe);
        const ZoomRun fast = animatedZoom(2000, 120, probe);
        QVERIFY2(std::abs(slow.zoomAtProbe - fast.zoomAtProbe) < 1e-9,
                 qPrintable(QStringLiteral("at %1 ms: %2 at 60 Hz, %3 at 120 Hz")
                                .arg(probe).arg(slow.zoomAtProbe).arg(fast.zoomAtProbe)));
    }
    for (const qint64 probe : {50, 200, 600}) {
        const QPointF slow = flingPosition(60, probe);
        const QPointF fast = flingPosition(120, probe);
        QVERIFY2(std::hypot(slow.x() - fast.x(), slow.y() - fast.y()) < 1e-6,
                 qPrintable(QStringLiteral("the fling differs at %1 ms").arg(probe)));
    }
}

QPointF TestGraphView::flingPosition(int hz, qint64 probeAt, bool *stoppedAfterwards)
{
    ui::GraphView view;
    view.resize(1280, 800);
    view.setTimeline(generated(2000));
    qint64 now = 0;
    view.setClock([&now] { return now; });
    view.centreOn(view.contentRect().center());
    QPoint where(1200, 400);
    QTest::mousePress(&view, Qt::LeftButton, {}, where);
    for (int step = 0; step < 10; ++step) {
        now += 8;
        where -= QPoint(20, 0);
        QTest::mouseMove(&view, where);
    }
    QTest::mouseRelease(&view, Qt::LeftButton, {}, where);
    const qint64 released = now;
    for (int frame = 1; std::llround(frame * 1000.0 / hz) < probeAt; ++frame) {
        now = released + qint64(std::llround(frame * 1000.0 / hz));
        view.advanceFrame();
    }
    now = released + probeAt;
    view.advanceFrame();
    const QPointF centre = view.canvasAt(QPointF(640, 400));
    if (stoppedAfterwards) {
        now = released + 5000;
        view.advanceFrame();
        *stoppedAfterwards = !view.isMoving();
    }
    return centre;
}

void TestGraphView::aFlingSlowsDownAndStops()
{
    ui::Motion::setEnabled(true);
    const QPointF letGo = flingPosition(120, 0);
    const QPointF early = flingPosition(120, 100);
    const QPointF later = flingPosition(120, 400);
    bool stopped = false;
    const QPointF last = flingPosition(120, 3000, &stopped);
    // Dragged to the left, so the view keeps travelling towards the right of the drawing.
    QVERIFY(early.x() > letGo.x() + 50);
    QVERIFY(later.x() > early.x());
    QVERIFY2((early.x() - letGo.x()) / 100 > (later.x() - early.x()) / 300, "a fling has to slow down");
    QVERIFY(last.x() - later.x() < later.x() - letGo.x());
    QVERIFY(stopped);
}

void TestGraphView::animationsOffJumpStraightThere()
{
    ui::Motion::setEnabled(false);
    ui::GraphView view;
    view.resize(1280, 800);
    view.setTimeline(generated(500));
    qint64 now = 0;
    view.setClock([&now] { return now; });
    const qreal before = view.zoom();
    view.zoomAt(0.5, QPointF(300, 300));
    QVERIFY(!view.isMoving());
    QCOMPARE(qRound(view.zoom() * 1000), qRound(before * 0.5 * 1000));

    QPoint where(1200, 400);
    QTest::mousePress(&view, Qt::LeftButton, {}, where);
    for (int step = 0; step < 10; ++step) {
        now += 8;
        where -= QPoint(20, 0);
        QTest::mouseMove(&view, where);
    }
    QTest::mouseRelease(&view, Qt::LeftButton, {}, where);
    QVERIFY2(!view.isMoving(), "no fling while animations are off");
    ui::Motion::setEnabled(true);
}

QTEST_MAIN(TestGraphView)
#include "tst_graphview.moc"
