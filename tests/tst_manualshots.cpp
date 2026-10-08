#include "app/settings/AppSettings.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/model/FileTreeModel.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/Timeline.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"
#include "ui/ThemeController.h"
#include "ui/components/PopupPanel.h"
#include "ui/components/RegionSplit.h"
#include "ui/dialogs/ActionEditorDialog.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/LineUpDialog.h"
#include "ui/dialogs/RunActionDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/shell/RailNav.h"
#include "ui/shell/RailTimeline.h"
#include "ui/shell/VersionPicker.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/views/ChangesView.h"
#include "ui/views/ActionsView.h"
#include "ui/views/HelpView.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/NoticeBar.h"
#include "ui/widgets/SnapshotComposer.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QImage>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeView>

using namespace gitease;
using namespace gitease::core;
using test::track;

/// Takes the pictures in Help → Documentation (resources/manual/en/images) from the real project page,
/// on a made-up project. Runs only with GITEASE_MANUAL_SHOTS naming the folder to write to; run it with
/// QT_SCALE_FACTOR=1.5 so the pictures stay sharp on high-density screens.
class TestManualShots : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        m_out = qEnvironmentVariable("GITEASE_MANUAL_SHOTS");
        if (m_out.isEmpty())
            QSKIP("set GITEASE_MANUAL_SHOTS to the folder the manual's pictures go to");
        QDir().mkpath(m_out);
        Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
        m_theme = std::make_unique<ui::ThemeController>(QString());
        m_theme->apply(app::ThemeMode::Dark);
        m_platform = platform::createPlatform();
    }

    void pictures()
    {
        // ---- A made-up project with a few people's history ----
        QTemporaryDir online;
        const QString server = QDir(online.path()).filePath(QStringLiteral("moonlit-harbor.git"));
        test::TempRepo repo(QStringLiteral("Moonlit Harbor"));
        QVERIFY(repo.isValid());
        repo.git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), server});
        const QString root = repo.root();

        write(root, QStringLiteral("README.md"), "# Moonlit Harbor\n\nAn illustrated story about a lighthouse keeper.\n");
        write(root, QStringLiteral("chapters/chapter-1.md"), chapter(1));
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm\n3. The keeper's choice\n");
        commit(root, ada(), 120, QStringLiteral("First draft of chapter one"));
        writePicture(root, QStringLiteral("art/cover.png"), QColor(28, 58, 110), QColor(240, 200, 120));
        commit(root, mert(), 100, QStringLiteral("feat: Cover sketch"));
        write(root, QStringLiteral("chapters/chapter-1.md"), chapter(2));
        commit(root, ada(), 80, QStringLiteral("Chapter one: the harbour at night"));
        writePicture(root, QStringLiteral("art/hero.png"), QColor(70, 40, 90), QColor(250, 120, 90));
        commit(root, lin(), 50, QStringLiteral("art: Hero turnaround"));
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm\n3. The keeper's choice\n4. Morning\n");
        commit(root, mert(), 30, QStringLiteral("fix: Typo in the outline"));

        // ---- The real project page ----
        QTemporaryDir settingsFolder;
        QSettings raw(settingsFolder.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        app::AppSettings settings(raw);
        core::QtHttpClient http(QStringLiteral("GitEase-test"));
        ui::Connections connections(*m_platform, settings, http);
        QObject helpers;
        ui::PresenceTracker::install(settings, &helpers);
        ui::Profile::install(settings, connections, &helpers);
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        ui::RepositoryPage page(service, *m_platform, connections.gitHub(), settings);
        page.resize(1320, 820);
        page.setAttribute(Qt::WA_DontShowOnScreen);
        page.show();
        // The person at this computer is Ada.
        runGit(root, {QStringLiteral("config"), QStringLiteral("user.name"), ada().name});
        runGit(root, {QStringLiteral("config"), QStringLiteral("user.email"), ada().email});
        runOk(service.openRepository(root));
        runOk(service.publishProject(server));

        // Another version, with work of its own.
        runOk(service.createVersion(QStringLiteral("new-ending")));
        write(root, QStringLiteral("chapters/chapter-3.md"), "# Chapter three\n\nThe keeper leaves the light burning and rows out.\n");
        commit(root, ada(), 20, QStringLiteral("feat: Alternative ending"));
        refresh(service);
        runOk(service.sync());
        runOk(service.switchVersion(QStringLiteral("main")));

        // A teammate uploads while we work: it shows as coming in.
        QTemporaryDir teammateFolder;
        const QString teammate = QDir(teammateFolder.path()).filePath(QStringLiteral("lin"));
        runGit(QString(), {QStringLiteral("clone"), QStringLiteral("-q"), server, teammate});
        writePicture(teammate, QStringLiteral("art/hero.png"), QColor(40, 30, 80), QColor(255, 150, 100));
        commit(teammate, lin(), 2, QStringLiteral("art: Warmer light on the hero"));
        runGit(teammate, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});

        // Notes and tags.
        const Timeline history = loadHistory(service);
        QVERIFY(history.rows.size() >= 5);
        const Snapshot latest = snapshotTitled(history, QStringLiteral("fix: Typo in the outline"));
        const Snapshot harbour = snapshotTitled(history, QStringLiteral("Chapter one: the harbour at night"));
        const Snapshot hero = snapshotTitled(history, QStringLiteral("art: Hero turnaround"));
        runOk(service.setSnapshotTags(hero, {QStringLiteral("in-review")}));
        runOk(service.setSnapshotTags(latest, {QStringLiteral("done")}));
        runOk(service.addNote(harbour, QString(), QStringLiteral("Love the fog here. Can we keep the last line for the trailer?")));
        runOk(service.addNote(harbour, QString(), QStringLiteral("@Lin Chen can the cover match this mood? @everyone review by Friday"),
                              {noteUserId(QStringLiteral("lin@moonlit.example")), QString(kEveryoneMention)}));

        // Work in progress.
        write(root, QStringLiteral("chapters/chapter-1.md"), chapter(3));
        write(root, QStringLiteral("chapters/chapter-2.md"), "# Chapter two\n\nThe storm arrives before midnight.\n");
        writePicture(root, QStringLiteral("art/cover.png"), QColor(12, 30, 70), QColor(250, 210, 120));
        refresh(service);
        runOk(service.checkOnline());
        QTest::qWait(1200);

        dismissNotices(page);
        auto *nav = page.findChild<ui::RailNav *>();
        auto *timeline = page.findChild<ui::RailTimeline *>();
        auto *changes = page.findChild<ui::ChangesView *>();
        QVERIFY(nav && timeline && changes);

        // The whole window, with a text file chosen.
        // Most pictures float the Content Viewer, so the screen they are about has the room; it is pinned
        // only where the file itself is the point.
        nav->setCurrentIndex(0);
        viewer(false);
        save(&page, QStringLiteral("window"));

        // The viewer on its own with a picture compared, then Changed files with the room to itself.
        viewer(true);
        pick(changes, QStringLiteral("art/cover.png"));
        for (ui::DiffView *preview : changes->findChildren<ui::DiffView *>()) {
            if (preview->isVisible())
                save(preview, QStringLiteral("viewer"));
        }
        viewer(false);
        save(changes, QStringLiteral("changed-files"));

        // Writing a snapshot's title.
        auto *composer = page.findChild<ui::SnapshotComposer *>();
        QVERIFY(composer);
        for (QLineEdit *edit : composer->findChildren<QLineEdit *>()) {
            if (edit->placeholderText() == Localization::instance().text(QStringLiteral("composer.titlePlaceholder"))) {
                edit->setFocus();
                QTest::keyClicks(edit, QStringLiteral("Chapter one: the keeper's lantern"));
            }
        }
        QTest::qWait(200);
        save(composer, QStringLiteral("composer"));

        // The rail: version, Sync, what came in, tags and notes.
        save(timeline->parentWidget(), QStringLiteral("rail"));

        // Every note, from the rail's foot.
        nav->setCurrentIndex(6);
        QTest::qWait(800);
        save(&page, QStringLiteral("notes"));
        // One snapshot's notes, as its note mark in the rail opens them.
        emit timeline->notesRequested(harbour.id);
        QTest::qWait(500);
        save(&page, QStringLiteral("notes-one"));

        // A snapshot with its notes.
        nav->setCurrentIndex(1);
        QTest::qWait(300);
        timeline->selectSnapshot(harbour.id);
        emit timeline->snapshotChosen(harbour); // as a click on its card does
        QTest::qWait(1000);
        save(&page, QStringLiteral("snapshot"));

        // Picking a version.
        auto *picker = page.findChild<ui::VersionPicker *>();
        QVERIFY(picker);
        picker->openPopup();
        QTest::qWait(300);
        for (QWidget *top : QApplication::topLevelWidgets()) {
            if (qobject_cast<ui::PopupPanel *>(top) && top->isVisible())
                save(top, QStringLiteral("version-picker"));
        }
        picker->closePopup();

        // All versions and the File tree.
        nav->setCurrentIndex(2);
        QTest::qWait(1200);
        save(&page, QStringLiteral("all-versions"));
        nav->setCurrentIndex(5);
        QTest::qWait(1500);
        save(&page, QStringLiteral("file-tree"));

        // Bringing in and lining up.
        {
            ui::BringInDialog dialog(service, QStringLiteral("new-ending"), QStringLiteral("main"), &page);
            dialog.setAttribute(Qt::WA_DontShowOnScreen);
            dialog.show();
            QTest::qWait(1200);
            save(&dialog, QStringLiteral("bring-in"));
        }
        {
            QList<VersionInfo> versions;
            runOk(service.loadVersions([&versions](const QList<VersionInfo> &loaded) { versions = loaded; }));
            ui::LineUpDialog dialog(versions, QStringLiteral("main"), {QStringLiteral("new-ending")}, true, &page);
            dialog.setAttribute(Qt::WA_DontShowOnScreen);
            dialog.show();
            QTest::qWait(200);
            save(&dialog, QStringLiteral("line-up"));
        }

        // Put aside.
        runOk(service.putAside());
        nav->setCurrentIndex(3);
        QTest::qWait(1000);
        save(&page, QStringLiteral("put-aside"));

        // Going back to an old snapshot.
        const Snapshot first = snapshotTitled(loadHistory(service), QStringLiteral("First draft of chapter one"));
        runOk(service.visitSnapshot(first));
        nav->setCurrentIndex(1);
        QTest::qWait(300);
        timeline->selectSnapshot(first.id);
        emit timeline->snapshotChosen(first);
        QTest::qWait(1000);
        save(&page, QStringLiteral("going-back"));
        runOk(service.returnToLatest());

        // Two versions changed the same line.
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm at sea\n3. The keeper's choice\n4. Morning\n");
        commit(root, ada(), 1, QStringLiteral("Outline: the storm happens at sea"));
        runOk(service.switchVersion(QStringLiteral("new-ending")));
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm on the rocks\n3. The keeper's choice\n");
        commit(root, ada(), 1, QStringLiteral("Outline: the storm hits the rocks"));
        refresh(service);
        runOk(service.switchVersion(QStringLiteral("main")));
        runOk(service.bringInVersion(QStringLiteral("new-ending")));
        nav->setCurrentIndex(0);
        QTest::qWait(800);
        viewer(true);
        pick(changes, QStringLiteral("notes/outline.txt"));
        save(&page, QStringLiteral("same-file"));
        viewer(false);
        runOk(service.cancelDecisions());

        // Help: what an error means.
        nav->setCurrentIndex(4);
        if (auto *help = page.findChild<ui::HelpView *>())
            help->showError(QStringLiteral("GE-408"));
        QTest::qWait(500);
        save(&page, QStringLiteral("error-library"));

        // Advanced mode: the Git console and Actions.
        settings.setAdvancedMode(true);
        page.setAdvancedMode(true);
        nav->setCurrentIndex(8);
        QTest::qWait(500);
        save(&page, QStringLiteral("git-console"));
        Action action;
        action.name = QStringLiteral("Get everything and update");
        action.description = QStringLiteral("Morning routine");
        action.steps = {{QStringLiteral("fetch --prune {server}"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("pull --ff-only"), {}, {}, ActionStep::When::IfPreviousWorked, false}};
        runOk(service.saveAction(action));
        Action tagAll;
        tagAll.name = QStringLiteral("Mark every version");
        tagAll.variables = {{QStringLiteral("mark"), ActionVariable::Kind::Ask, QStringLiteral("Name the mark"), {}, QStringLiteral("review")}};
        tagAll.steps = {{QStringLiteral("tag {mark}-{index}-{today} {item}"), QStringLiteral("branches"), {}, ActionStep::When::Always, false},
                        {QStringLiteral("push {server} --tags"), {}, {}, ActionStep::When::IfPreviousWorked, false}};
        runOk(service.saveAction(tagAll));
        nav->setCurrentIndex(9);
        QTest::qWait(800);
        save(&page, QStringLiteral("actions"));
        {
            Action saved;
            for (const Action &one : Actions::readAll(root)) {
                if (one.name == tagAll.name)
                    saved = one;
            }
            ui::ActionEditorDialog editor(saved, &page);
            editor.setAttribute(Qt::WA_DontShowOnScreen);
            editor.show();
            QTest::qWait(300);
            save(&editor, QStringLiteral("action-edit"));
            // Run it as a person would: Run, then the window's own Run button.
            auto *actionsView = page.findChild<ui::ActionsView *>();
            QVERIFY(actionsView);
            QTimer::singleShot(600, [] {
                if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                    dialog->accept();
            });
            actionsView->run(saved.id);
            QTest::qWait(4000);
            save(actionsView, QStringLiteral("action-log"));
        }
        {
            ui::RunActionDialog dialog(tagAll, &page);
            dialog.setAttribute(Qt::WA_DontShowOnScreen);
            dialog.show();
            QTest::qWait(200);
            save(&dialog, QStringLiteral("action-run"));
        }
    }

private:
    struct Person {
        QString name;
        QString email;
    };
    static Person ada() { return {QStringLiteral("Ada Moreno"), QStringLiteral("ada@moonlit.example")}; }
    static Person mert() { return {QStringLiteral("Mert Kaya"), QStringLiteral("mert@moonlit.example")}; }
    static Person lin() { return {QStringLiteral("Lin Chen"), QStringLiteral("lin@moonlit.example")}; }

    static QByteArray chapter(int draft)
    {
        QByteArray text = "# Chapter one\n\nThe harbour was quiet. Fog rolled in from the sea";
        text += draft >= 2 ? ", and the lighthouse cut through it in slow, patient circles.\n" : ".\n";
        text += "\nThe keeper climbed the stairs with a lantern in one hand.\n";
        if (draft >= 3)
            text += "\nAt the top she paused: a small boat was drifting towards the rocks.\n";
        return text;
    }

    static void write(const QString &root, const QString &relative, const QByteArray &content)
    {
        const QString path = QDir(root).filePath(relative);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

    /// A small illustration: a sky from `top` to a glow of `glow`, with a lighthouse.
    static void writePicture(const QString &root, const QString &relative, const QColor &top, const QColor &glow)
    {
        QImage image(640, 400, QImage::Format_RGB32);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient sky(0, 0, 0, 400);
        sky.setColorAt(0, top);
        sky.setColorAt(1, glow);
        painter.fillRect(image.rect(), sky);
        painter.setBrush(QColor(20, 24, 32));
        painter.setPen(Qt::NoPen);
        painter.drawRect(0, 320, 640, 80);
        painter.drawPolygon(QPolygon({QPoint(300, 320), QPoint(340, 320), QPoint(330, 160), QPoint(310, 160)}));
        painter.setBrush(glow.lighter(130));
        painter.drawEllipse(QPoint(320, 150), 18, 18);
        painter.end();
        const QString path = QDir(root).filePath(relative);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QVERIFY(image.save(path));
    }

    static void runGit(const QString &folder, const QStringList &arguments, const QStringList &environment = {})
    {
        QProcess git;
        if (!folder.isEmpty())
            git.setWorkingDirectory(folder);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (const QString &pair : environment)
            env.insert(pair.section(QLatin1Char('='), 0, 0), pair.section(QLatin1Char('='), 1));
        git.setProcessEnvironment(env);
        git.start(test::TempRepo::gitPath(), arguments);
        QVERIFY(git.waitForFinished(60000));
        QVERIFY2(git.exitCode() == 0, git.readAllStandardError().constData());
    }

    /// Saves everything in `folder` as a snapshot by `who`, `hoursAgo` hours ago.
    static void commit(const QString &folder, const Person &who, int hoursAgo, const QString &message)
    {
        const QString when = QDateTime::currentDateTime().addSecs(-hoursAgo * 3600).toString(Qt::ISODate);
        const QStringList env{QStringLiteral("GIT_AUTHOR_NAME=") + who.name, QStringLiteral("GIT_AUTHOR_EMAIL=") + who.email,
                              QStringLiteral("GIT_COMMITTER_NAME=") + who.name, QStringLiteral("GIT_COMMITTER_EMAIL=") + who.email,
                              QStringLiteral("GIT_AUTHOR_DATE=") + when, QStringLiteral("GIT_COMMITTER_DATE=") + when};
        runGit(folder, {QStringLiteral("add"), QStringLiteral("-A")});
        runGit(folder, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), message}, env);
    }

    void refresh(GitService &service) { runOk(service.refreshStatus()); }

    /// Pins the Content Viewer beside the screen, or lets it float (hidden until a file is clicked).
    static void viewer(bool pinned)
    {
        ui::RegionLayouts::instance().setViewerPinned(pinned);
        QTest::qWait(300);
        if (!pinned) {
            for (QWidget *top : QApplication::topLevelWidgets()) {
                for (ui::RegionSplit *regions : top->findChildren<ui::RegionSplit *>())
                    regions->dismiss(); // closed, as a click elsewhere would
            }
            QTest::qWait(300);
        }
    }

    /// Closes one-time notices (like "GitEase now keeps your own copy…"), which a person would have read.
    static void dismissNotices(QWidget &page)
    {
        for (ui::NoticeBar *notice : page.findChildren<ui::NoticeBar *>()) {
            if (!notice->isVisible())
                continue;
            for (QPushButton *button : notice->findChildren<QPushButton *>()) {
                if (button->text() == Localization::instance().text(QStringLiteral("project.ok")))
                    button->click();
            }
        }
        QTest::qWait(200);
    }

    Timeline loadHistory(GitService &service)
    {
        Timeline loaded;
        runOk(service.loadTimeline(false, [&loaded](const Timeline &timeline) { loaded = timeline; }));
        return loaded;
    }

    static Snapshot snapshotTitled(const Timeline &history, const QString &title)
    {
        for (const TimelineRow &row : history.rows) {
            if (!row.isKept && row.snapshot.subject == title)
                return row.snapshot;
        }
        return {};
    }

    /// Chooses `path` in Changed files, as a click would.
    static void pick(QWidget *changes, const QString &path)
    {
        for (QTreeView *tree : changes->findChildren<QTreeView *>()) {
            auto *model = qobject_cast<FileTreeModel *>(tree->model());
            if (!model)
                continue;
            const QModelIndex index = model->indexForPath(path);
            if (index.isValid()) {
                tree->setCurrentIndex(index);
                tree->scrollTo(index);
            }
        }
        QTest::qWait(1000);
    }

    void save(QWidget *widget, const QString &name)
    {
        QTest::qWait(150);
        QVERIFY2(widget->grab().save(QDir(m_out).filePath(name + QStringLiteral(".png"))), qPrintable(name));
    }

    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    QString m_out;
    std::unique_ptr<ui::ThemeController> m_theme;
    std::unique_ptr<platform::IPlatform> m_platform;
};

QTEST_MAIN(TestManualShots)
#include "tst_manualshots.moc"
