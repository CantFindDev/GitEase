#include "app/settings/AppSettings.h"
#include "core/fs/CaseMismatchScanner.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/shell/RailNav.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "core/model/Timeline.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <QProcess>
#include <QTest>
#include <QTimer>

using namespace gitease;
using namespace gitease::core;

/// How long the interface thread is blocked while a big project opens and refreshes (docs/10):
/// `measure` guards the backend on a generated project; `screens` measures the whole project page
/// and runs only with GITEASE_BIG naming a real big project.
class TestBigProject : public QObject {
    Q_OBJECT
    /// Makes a git project at `root` with `assets` files, each with a .meta beside it, in one snapshot.
    static bool makeBigProject(const QString &root, int assets);
private slots:
    void screens()
    {
        // The real project page on the big project: how long the interface freezes while it opens,
        // refreshes, and while each screen is shown.
        const QString root = qEnvironmentVariable("GITEASE_BIG");
        if (root.isEmpty())
            QSKIP("set GITEASE_BIG to a big repository");
        core::Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
        QTemporaryDir dir;
        QSettings raw(dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        app::AppSettings settings(raw);
        auto platform = platform::createPlatform();
        core::QtHttpClient http(QStringLiteral("GitEase-test"));
        ui::Connections connections(*platform, settings, http);
        ui::HostSession &session = connections.gitHub();
        ui::PresenceTracker::install(settings, qApp);
        ui::Profile::install(settings, connections, qApp);
        GitService service(GitExecutable{test::TempRepo::gitPath(), platform.get()});
        ui::RepositoryPage page(service, *platform, session, settings);
        page.resize(1600, 1000);
        page.setAttribute(Qt::WA_DontShowOnScreen); // drawn and timed, but never put on the person's screen
        page.show();
        QTest::qWait(200); // never exposed: it is kept off the screen

        qint64 worst = 0;
        QElapsedTimer clock;
        clock.start();
        qint64 last = clock.elapsed();
        QTimer ticker;
        ticker.setInterval(5);
        connect(&ticker, &QTimer::timeout, [&] {
            const qint64 now = clock.elapsed();
            worst = std::max(worst, now - last);
            last = now;
        });
        ticker.start();
        const auto settle = [&](const char *what, int ms) {
            worst = 0;
            last = clock.elapsed();
            QTest::qWait(ms);
            qInfo().noquote() << what << "longest freeze" << worst << "ms";
        };
        service.openRepository(root);
        settle("open page", 8000);
        service.refreshStatus();
        settle("refresh page", 4000);
        auto *nav = page.findChild<ui::RailNav *>();
        QVERIFY(nav);
        const std::pair<int, const char *> screens[] = {{1, "History"}, {2, "All versions"}, {5, "File tree"}, {0, "Changed files"}};
        for (const auto &[index, name] : screens) {
            worst = 0;
            last = clock.elapsed();
            nav->setCurrentIndex(index);
            settle(name, 4000);
        }
        nav->setCurrentIndex(5);
        QTest::qWait(3000);
        service.refreshStatus();
        settle("refresh with File tree", 4000);
    }

    void measure()
    {
        // A Unity-sized project unless GITEASE_BIG names a real one: 20,000 assets, each with its .meta.
        QTemporaryDir made;
        QString root = qEnvironmentVariable("GITEASE_BIG");
        if (root.isEmpty()) {
            QVERIFY(made.isValid());
            root = made.path();
            QVERIFY(makeBigProject(root, 20000));
        }
        auto platform = platform::createPlatform();
        GitService service(GitExecutable{test::TempRepo::gitPath(), platform.get()});

        // A tick every 5 ms; the longest gap between ticks is the longest freeze.
        qint64 worst = 0;
        QElapsedTimer clock;
        clock.start();
        qint64 last = 0;
        QTimer ticker;
        ticker.setInterval(5);
        connect(&ticker, &QTimer::timeout, [&] {
            const qint64 now = clock.elapsed();
            worst = std::max(worst, now - last);
            last = now;
        });
        ticker.start();
        const auto run = [&](const char *what, GitOperation *operation) -> qint64 {
            worst = 0;
            last = clock.elapsed();
            QElapsedTimer took;
            took.start();
            const auto outcome = test::track(operation);
            QDeadlineTimer limit(120000);
            while (!outcome->finished && !limit.hasExpired())
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            QTest::qWait(50);
            qInfo().noquote() << what << "took" << took.elapsed() << "ms, longest freeze" << worst << "ms";
            return worst;
        };
        QProcess list;
        list.setWorkingDirectory(root);
        list.start(test::TempRepo::gitPath(), {QStringLiteral("ls-files")});
        list.waitForFinished();
        const QStringList tracked = QString::fromUtf8(list.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QElapsedTimer scan;
        scan.start();
        findCaseMismatches(root, tracked);
        const qint64 scanTime = scan.elapsed();
        qInfo().noquote() << "case scan of" << tracked.size() << "files took" << scanTime << "ms";
        run("open", service.openRepository(root));
        // Found 2026-10-05: the capital-letter check read every folder of the project on the interface
        // thread at each refresh, freezing a big project for seconds. Nothing may freeze it that long.
        // Measured against the check itself on this computer, so a fast disk can't hide it: off the
        // interface thread, no refresh freezes for anything like as long as the check takes.
        for (int i = 0; i < 3; ++i)
            QVERIFY2(run("refresh", service.refreshStatus()) < std::max<qint64>(scanTime / 2, 60), "a refresh froze the interface");
        run("timeline", service.loadTimeline(false, [](const Timeline &) {}));
        run("all versions", service.loadTimeline(true, [](const Timeline &) {}));

    }
};

bool TestBigProject::makeBigProject(const QString &root, int assets)
{
    // git fast-import writes the whole first snapshot at once, then checkout puts the files on disk.
    QByteArray stream;
    QList<QByteArray> paths;
    for (int i = 0; i < assets; ++i) {
        const QByteArray path = QStringLiteral("Assets/Area%1/Group%2/Asset_%3.prefab").arg(i / 500, 2, 10, QLatin1Char('0'))
                                    .arg(i / 20 % 25, 2, 10, QLatin1Char('0')).arg(i % 20, 2, 10, QLatin1Char('0')).toUtf8();
        paths << path << path + ".meta";
    }
    int mark = 1;
    for (const QByteArray &path : std::as_const(paths)) {
        const QByteArray data = "content of " + path + "\n";
        stream += "blob\nmark :" + QByteArray::number(mark++) + "\ndata " + QByteArray::number(data.size()) + "\n" + data + "\n";
    }
    stream += "commit refs/heads/main\ncommitter Demo <d@e.x> 1700000000 +0000\ndata 5\nFirst\n";
    for (int i = 0; i < paths.size(); ++i)
        stream += "M 100644 :" + QByteArray::number(i + 1) + " " + paths.at(i) + "\n";
    stream += "\n";
    const auto git = [&root](const QStringList &arguments, const QByteArray &input = {}) {
        QProcess process;
        process.setWorkingDirectory(root);
        process.start(test::TempRepo::gitPath(), arguments);
        if (!input.isEmpty()) {
            process.write(input);
            process.closeWriteChannel();
        }
        return process.waitForFinished(120000) && process.exitCode() == 0;
    };
    return git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")})
        && git({QStringLiteral("fast-import"), QStringLiteral("--quiet")}, stream)
        && git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("main")});
}

QTEST_MAIN(TestBigProject)
#include "tst_bigproject.moc"
