#include "app/settings/AppSettings.h"
#include "app/settings/ProfileStore.h"
#include "app/settings/RecentReposStore.h"
#include "core/errors/ErrorCatalog.h"
#include "core/errors/UserFacingError.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/model/FileTreeModel.h"
#include "core/model/Timeline.h"
#include "core/process/GitLocator.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/ShaderGraphDemo.h"
#include "support/TempRepo.h"
#include "ui/MainWindow.h"
#include "ui/tutorial/TourOverlay.h"
#include "core/tutorial/PracticeProject.h"
#include "ui/ThemeController.h"
#include "ui/WindowManager.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/RegionSplit.h"
#include "ui/dialogs/CapybaraDialog.h"
#include "ui/dialogs/ComponentGalleryDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/SecretWarningDialog.h"
#include "ui/dialogs/ProfileDialog.h"
#include "ui/dialogs/ProjectSettingsDialog.h"
#include "ui/dialogs/SettingsDialog.h"
#include "ui/dialogs/ThemeEditorDialog.h"
#include "ui/widgets/ColorPicker.h"
#include "ui/dialogs/SampleProjectsDialog.h"
#include "ui/dialogs/ShortcutsDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/OnboardingPage.h"
#include "ui/pages/RepositoryTabs.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/shell/Profile.h"
#include "ui/shell/RailNav.h"
#include "ui/shell/RailTimeline.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/views/ActivityView.h"
#include "ui/widgets/ShaderGraphView.h"
#include "ui/widgets/SnapshotComposer.h"

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QImage>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeView>

using namespace gitease;
using namespace gitease::core;
using test::track;

/// Takes pictures of the whole window and its dialogs for a look review, on made-up projects and
/// settings of its own. Runs only with GITEASE_UI_SHOTS naming the folder to write to;
/// GITEASE_UI_THEME=light takes them in the light theme.
class TestUiShots : public QObject {
    Q_OBJECT
private slots:
    void pictures()
    {
        m_out = qEnvironmentVariable("GITEASE_UI_SHOTS");
        if (m_out.isEmpty())
            QSKIP("set GITEASE_UI_SHOTS to the folder the pictures go to");
        QDir().mkpath(m_out);
        const bool light = qEnvironmentVariable("GITEASE_UI_THEME") == QLatin1String("light");

        const std::unique_ptr<platform::IPlatform> platform = platform::createPlatform();
        QTemporaryDir settingsFolder;
        QSettings raw(settingsFolder.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        app::AppSettings settings(raw);
        app::RecentReposStore recents(raw);
        app::ProfileStore profiles(raw);
        settings.setThemeMode(light ? app::ThemeMode::Light : app::ThemeMode::Dark);
        core::QtHttpClient http(QStringLiteral("GitEase-test"));
        ui::Connections connections(*platform, settings, http);
        ui::ThemeController theme(platform->preferredWidgetStyle());
        ui::ThumbnailService::instance().setPlatform(platform.get());
        Localization::instance().load(QStringLiteral("en"), false);
        ErrorCatalog::load();
        theme.apply(settings.themeMode());
        ui::Icons::instance().load();
        ui::Motion::setEnabled(false);
        ui::Profile::install(settings, connections, qApp);
        ui::Profile::instance().useProfiles(profiles, recents);

        // A question GitEase asks in a window of its own would stop the run: picture it and close it.
        QTimer modalWatch;
        connect(&modalWatch, &QTimer::timeout, this, [this] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                dialog->grab().save(QDir(m_out).filePath(QStringLiteral("modal-%1.png").arg(++m_modals)));
                dialog->reject();
            }
        });
        modalWatch.start(700);

        // ---- Two made-up projects ----
        test::TempRepo repo(QStringLiteral("Moonlit Harbor"));
        test::TempRepo second(QStringLiteral("Paper Boats"));
        QVERIFY(repo.isValid() && second.isValid());
        const QString root = repo.root();
        write(root, QStringLiteral("README.md"), "# Moonlit Harbor\n\nAn illustrated story about a lighthouse keeper.\n");
        write(root, QStringLiteral("chapters/chapter-1.md"), "# Chapter one\n\nThe harbour was quiet.\n");
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm\n");
        write(root, QStringLiteral("tools/export_pages.py"),
              "# Writes every chapter out as a page for the printer.\n"
              "import pathlib\n\n"
              "PAGE_WIDTH = 148  # millimetres\n\n"
              "def export(folder: str) -> int:\n"
              "    \"\"\"Returns how many pages were written.\"\"\"\n"
              "    count = 0\n"
              "    for chapter in sorted(pathlib.Path(folder).glob(\"*.md\")):\n"
              "        print(f\"Exporting {chapter.name}\")\n"
              "        count += 1\n"
              "    return count\n");
        write(root, QStringLiteral("shaders/Ocean Surface.shadergraph"), test::demoShaderGraph(false));
        write(root, QStringLiteral("scenes/Harbour.blend"), "BLENDER-v300"); // gives the tab strip its "Open in Blender"
        commit(root, ada(), 120, QStringLiteral("First draft of chapter one"));
        writePicture(root, QStringLiteral("art/cover.png"), QColor(28, 58, 110), QColor(240, 200, 120));
        commit(root, mert(), 100, QStringLiteral("feat: Cover sketch"));
        write(root, QStringLiteral("chapters/chapter-1.md"), "# Chapter one\n\nThe harbour was quiet. Fog rolled in.\n");
        commit(root, ada(), 80, QStringLiteral("Chapter one: the harbour at night, with a much longer title than fits"));
        writePicture(root, QStringLiteral("art/hero.png"), QColor(70, 40, 90), QColor(250, 120, 90));
        commit(root, lin(), 50, QStringLiteral("art: Hero turnaround"));
        write(root, QStringLiteral("notes/outline.txt"), "1. The harbour at night\n2. The storm\n3. Morning\n");
        commit(root, mert(), 30, QStringLiteral("fix: Typo in the outline"));
        runGit(root, {QStringLiteral("config"), QStringLiteral("user.name"), ada().name});
        runGit(root, {QStringLiteral("config"), QStringLiteral("user.email"), ada().email});
        runGit(root, {QStringLiteral("branch"), QStringLiteral("new-ending")});
        // Lin changed chapter one in the other version lately: its tag and the notice (docs/17 TA-5).
        runGit(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("new-ending")});
        write(root, QStringLiteral("chapters/chapter-1.md"), "# Chapter one\n\nThe harbour was quiet, and then the lamp went out.\n");
        commit(root, lin(), 6, QStringLiteral("A darker opening for the new ending"));
        runGit(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-")});
        write(root, QStringLiteral("chapters/chapter-1.md"), "# Chapter one\n\nThe harbour was quiet. Fog rolled in from the sea.\n");
        write(root, QStringLiteral("chapters/chapter-2.md"), "# Chapter two\n\nThe storm arrives before midnight.\n");
        write(root, QStringLiteral("tools/export_pages.py"),
              "# Writes every chapter out as a page for the printer.\n"
              "import pathlib\n\n"
              "PAGE_WIDTH = 148  # millimetres\n"
              "BLEED = 3.5\n\n"
              "def export(folder: str, skip_drafts: bool = True) -> int:\n"
              "    \"\"\"Returns how many pages were written.\"\"\"\n"
              "    count = 0\n"
              "    for chapter in sorted(pathlib.Path(folder).glob(\"*.md\")):\n"
              "        if skip_drafts and chapter.stem.endswith(\"-draft\"):\n"
              "            continue\n"
              "        print(f\"Exporting {chapter.name} with {BLEED} mm bleed\")\n"
              "        count += 1\n"
              "    return count\n");
        writePicture(root, QStringLiteral("art/cover.png"), QColor(12, 30, 70), QColor(250, 210, 120));
        write(root, QStringLiteral("shaders/Ocean Surface.shadergraph"), test::demoShaderGraph(true));
        write(second.root(), QStringLiteral("README.md"), "# Paper Boats\n");
        commit(second.root(), ada(), 24 * 26, QStringLiteral("Start"));
        // Three ways of working for the Activity section: a little every day, one big day, now and then.
        int page = 0;
        const auto work = [&](const Person &who, int hoursAgo, const QString &title) {
            write(second.root(), QStringLiteral("pages/page-%1.md").arg(++page), "A page.\n");
            commit(second.root(), who, hoursAgo, title);
        };
        for (int day = 20; day >= 0; --day) {
            work(ada(), day * 24 + 5, QStringLiteral("Page %1, first pass").arg(21 - day));
            work(ada(), day * 24 + 2, QStringLiteral("fix: Page %1 after reading it aloud").arg(21 - day));
        }
        for (int i = 0; i < 15; ++i)
            work(mert(), 9 * 24 + 1, QStringLiteral("art: Boat study %1").arg(i + 1));
        work(mert(), 6 * 24 + 1, QStringLiteral("art: The chosen boat"));
        for (const int day : {18, 17, 11, 4, 3})
            work(lin(), day * 24 + 3, QStringLiteral("Letters for day %1").arg(day));
        runGit(second.root(), {QStringLiteral("config"), QStringLiteral("user.name"), ada().name});
        runGit(second.root(), {QStringLiteral("config"), QStringLiteral("user.email"), ada().email});

        // ---- The window, from its first moment ----
        ui::WindowManager windows(*platform, settings, recents, theme, connections);
        windows.start();
        QTest::qWait(500);
        ui::MainWindow *window = nullptr;
        for (QWidget *top : QApplication::topLevelWidgets()) {
            if (auto *main = qobject_cast<ui::MainWindow *>(top))
                window = main;
        }
        QVERIFY(window);
        window->resize(1320, 820);
        QTest::qWait(300);
        save(window, QStringLiteral("01-looking-for-git"));

        const GitExecutable executable{test::TempRepo::gitPath(), platform.get()};
        GitService scratch(executable);
        windows.setBackend(&scratch, [executable](QObject *parent) -> IGitBackend * { return new GitService(executable, parent); });
        QTest::qWait(800);

        // The introduction, step by step. The name fields are left as found, so nothing is saved.
        if (auto *onboarding = window->findChild<ui::OnboardingPage *>(); onboarding && onboarding->isVisible()) {
            onboarding->setTutorialOffered(false); // the tutorial over it is pictured by tst_tutorialwalk
            auto *steps = onboarding->findChild<QStackedWidget *>();
            QVERIFY(steps);
            for (int step = 0; step < steps->count(); ++step) {
                save(window, QStringLiteral("02-introduction-%1").arg(step + 1));
                ui::PillButton *next = nullptr;
                for (ui::PillButton *button : onboarding->findChildren<ui::PillButton *>()) {
                    if (!button->isVisible() || !button->isEnabled() || steps->isAncestorOf(button))
                        continue;
                    if (!next || button->mapTo(onboarding, QPoint()).x() > next->mapTo(onboarding, QPoint()).x())
                        next = button;
                }
                if (!next)
                    break;
                next->click();
                QTest::qWait(400);
            }
        }
        settings.setOnboardingDone(true);
        save(window, QStringLiteral("03-projects-empty"));

        // ---- A project, then a second one beside it ----
        windows.openFolder(root);
        QTest::qWait(3000);
        save(window, QStringLiteral("04-project-changed-files"));
        // The composer's note box: empty, written in, then added.
        if (auto *composer = visibleChild<ui::SnapshotComposer>(window)) {
            for (ui::PillButton *button : composer->findChildren<ui::PillButton *>()) {
                if (button->isVisible() && button->text() == core::L(QStringLiteral("composer.leaveNote")))
                    button->click();
            }
            QTest::qWait(300);
            save(composer, QStringLiteral("04-composer-note-empty"));
            if (auto *note = qobject_cast<QLineEdit *>(QApplication::focusWidget()))
                note->setText(QStringLiteral("Check the harbour colours before printing"));
            QTest::qWait(200);
            save(composer, QStringLiteral("04-composer-note-written"));
            if (QWidget *focus = QApplication::focusWidget()) // none when the run started behind another program
                QTest::keyClick(focus, Qt::Key_Return);
            QTest::qWait(200);
            save(composer, QStringLiteral("04-composer-note-added"));
            composer->clearMessage();
        }
        windows.openFolder(second.root());
        QTest::qWait(2500);
        save(window, QStringLiteral("05-second-project-nothing-changed"));
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QTest::qWait(800);

        settings.setAdvancedMode(true);
        if (window->projects())
            window->projects()->setAdvancedMode(true);
        QTest::qWait(800);
        // The rail's foot sections start open; folded once for its picture, then open again.
        save(window, QStringLiteral("05-rail-sections-open"));
        ui::RegionLayouts::instance().setRailSectionsFolded(true);
        QTest::qWait(800);
        save(window, QStringLiteral("05-rail-sections-folded"));
        ui::RegionLayouts::instance().setRailSectionsFolded(false);
        QTest::qWait(800);
        ui::RailNav *nav = visibleChild<ui::RailNav>(window);
        QVERIFY(nav);
        for (int section = 0; section < 12; ++section) {
            nav->setCurrentIndex(section);
            if (nav->currentIndex() != section)
                break;
            QTest::qWait(1200);
            save(window, QStringLiteral("06-section-%1").arg(section, 2, 10, QLatin1Char('0')));
        }

        // Activity on the project with a longer history: everyone, one person picked out, and narrow.
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QTest::qWait(800);
        if (ui::RailNav *other = visibleChild<ui::RailNav>(window)) {
            other->setCurrentIndex(10);
            QTest::qWait(1500);
            save(window, QStringLiteral("06-activity-everyone"));
            if (auto *activity = visibleChild<ui::ActivityView>(window)) {
                if (auto *people = activity->findChild<QListView *>(); people && people->model()->rowCount() > 1) {
                    const QModelIndex mert = people->model()->index(1, 0);
                    QTest::mouseClick(people->viewport(), Qt::LeftButton, {}, people->visualRect(mert).center());
                    QTest::qWait(400);
                    save(window, QStringLiteral("06-activity-one-person"));
                }
                for (ui::SegmentedToggle *toggle : activity->findChildren<ui::SegmentedToggle *>())
                    toggle->setCurrentIndex(toggle->currentIndex() == 0 ? 2 : toggle->currentIndex());
                QTest::qWait(400);
                save(window, QStringLiteral("06-activity-year-steadiest"));
            }
            window->resize(900, 820);
            QTest::qWait(500);
            save(window, QStringLiteral("06-activity-narrow"));
            window->resize(1320, 820);
            other->setCurrentIndex(0);
        }
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QTest::qWait(800);

        // A file chosen in Changed files, with the Content Viewer beside it.
        nav->setCurrentIndex(0);
        QTest::qWait(600);
        pick(window, QStringLiteral("art/cover.png"));
        save(window, QStringLiteral("07-picture-chosen"));
        pick(window, QStringLiteral("chapters/chapter-1.md"));
        save(window, QStringLiteral("07-text-chosen"));
        pick(window, QStringLiteral("tools/export_pages.py"));
        save(window, QStringLiteral("07-code-chosen"));
        pick(window, QStringLiteral("shaders/Ocean Surface.shadergraph"));
        save(window, QStringLiteral("07-shader-graph-chosen"));
        if (auto *graph = visibleChild<ui::ShaderGraphView>(window)) {
            save(graph, QStringLiteral("07-shader-graph-changes"));
            if (auto *mode = graph->findChild<ui::SegmentedToggle *>()) {
                mode->setCurrentIndex(1);
                QTest::qWait(300);
                save(graph, QStringLiteral("07-shader-graph-now"));
                mode->setCurrentIndex(2);
            }
        }
        {
            // The viewer on its own at the size of a popped-out window, whole and close up.
            ui::ShaderGraphView large;
            large.resize(1400, 860);
            large.show();
            large.showGraphs(test::demoShaderGraph(false), test::demoShaderGraph(true));
            QTest::qWait(800);
            save(&large, QStringLiteral("07-shader-graph-large"));
            large.setZoom(1.0);
            QTest::qWait(600);
            save(&large, QStringLiteral("07-shader-graph-close"));
            // A graph from before Shader Graph 10: its master node is a node, no stack.
            large.showGraphs(test::legacyShaderGraph(2.0, false), test::legacyShaderGraph(3.0, true));
            QTest::qWait(800);
            save(&large, QStringLiteral("07-shader-graph-legacy"));
        }

        // A snapshot in History.
        GitService reader(executable);
        runOk(reader.openRepository(root));
        Timeline history;
        runOk(reader.loadTimeline(false, [&history](const Timeline &timeline) { history = timeline; }));
        if (auto *timeline = visibleChild<ui::RailTimeline>(window); timeline && history.rows.size() > 2) {
            nav->setCurrentIndex(1);
            QTest::qWait(300);
            const Snapshot chosen = history.rows.at(2).snapshot;
            timeline->selectSnapshot(chosen.id);
            emit timeline->snapshotChosen(chosen);
            QTest::qWait(1200);
            save(window, QStringLiteral("08-snapshot"));
        }

        // As small as the window goes.
        nav->setCurrentIndex(0);
        window->resize(window->minimumSize());
        QTest::qWait(600);
        save(window, QStringLiteral("09-smallest-window"));
        window->resize(1320, 820);
        QTest::qWait(400);

        // ---- Windows of their own ----
        {
            ui::SettingsDialog dialog(settings, window);
            shootPages(dialog, QStringLiteral("10-settings"));
        }
        {
            // Advanced mode on: the yellow advanced options and the red danger zone show.
            settings.setAdvancedMode(true);
            ui::SettingsDialog dialog(settings, window);
            shootPages(dialog, QStringLiteral("10-settings-advanced"));
            settings.setAdvancedMode(false);
        }
        {
            ui::ThemeEditorDialog dialog({}, window);
            shootDialog(dialog, QStringLiteral("10-theme-editor"));
            // A colour changed: the whole program is drawn with it at once, and Undo puts it back.
            auto *picker = dialog.findChild<ui::ColorPicker *>();
            QVERIFY(picker);
            emit picker->colorEdited(QColor(0x2f, 0x5d, 0x50));
            QTest::qWait(400);
            save(&dialog, QStringLiteral("10-theme-editor-changed"));
            save(window, QStringLiteral("10-theme-editor-behind"));
            for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
                if (button->text() == core::L(QStringLiteral("themeEditor.undo")))
                    button->click();
            }
            QTest::qWait(300);
            // A code colour chosen: the sample of code shows under the picker.
            if (auto *list = dialog.findChild<QListView *>()) {
                const QString comments = core::L(QStringLiteral("themeEditor.slot.syntax_comment"));
                for (int row = 0; row < list->model()->rowCount(); ++row) {
                    if (list->model()->index(row, 0).data().toString() == comments)
                        list->setCurrentIndex(list->model()->index(row, 0));
                }
            }
            QTest::qWait(300);
            save(&dialog, QStringLiteral("10-theme-editor-code"));
        }
        {
            ui::ProjectSettingsDialog dialog(reader, true, {}, window);
            shootPages(dialog, QStringLiteral("11-project-settings"));
        }
        {
            ui::ShortcutsDialog dialog(window);
            shootDialog(dialog, QStringLiteral("12-shortcuts"));
        }
        {
            ui::SampleProjectsDialog dialog(window);
            shootDialog(dialog, QStringLiteral("12-sample-projects"));
        }
        {
            ui::ErrorDialog dialog(core::blocked(QStringLiteral("guard_renameMainOnline")), window);
            shootDialog(dialog, QStringLiteral("13-problem"));
        }
        {
            ui::ProfileDialog dialog(connections.gitHub(), profiles.activeId(), window);
            shootDialog(dialog, QStringLiteral("14-profile"));
        }
        {
            ui::ComponentGalleryDialog dialog(window);
            shootDialog(dialog, QStringLiteral("15-components"));
        }
        {
            ui::CapybaraDialog dialog(ui::capybaraFor(QStringLiteral("ada@example.com")), window);
            shootDialog(dialog, QStringLiteral("19-make-a-capybara"));
        }
        {
            const QList<core::SecretFinding> findings{
                {QStringLiteral("server/config.json"), QStringLiteral("awsKey"), 12, QStringLiteral("AKIA••••")},
                {QStringLiteral("server/config.json"), QStringLiteral("password"), 14, QString()},
                {QStringLiteral(".env"), QStringLiteral("envFile"), 0, QString()}};
            ui::SecretWarningDialog dialog(findings, true, window);
            shootDialog(dialog, QStringLiteral("19-passwords-and-keys"));
        }

        // The tutorial in its practice project: the first steps, one done by "Change it for me".
        {
            QTemporaryDir practicePlace;
            core::PracticeProject::setFolders(QDir(practicePlace.path()).filePath(QStringLiteral("GitEase practice")),
                                              QDir(practicePlace.path()).filePath(QStringLiteral("online.git")));
            window->startTutorial();
            QTest::qWait(6000);
            const auto press = [window](const QString &key) {
                for (ui::PillButton *button : window->findChildren<ui::PillButton *>()) {
                    if (button->isVisible() && button->text() == core::L(key)) {
                        button->click();
                        return true;
                    }
                }
                return false;
            };
            saveWithTour(window, QStringLiteral("20-tutorial-1-welcome"));
            for (int step = 2; step <= 3; ++step) {
                press(QStringLiteral("tutorial.next"));
                QTest::qWait(2500);
                saveWithTour(window, QStringLiteral("20-tutorial-%1").arg(step));
            }
            press(QStringLiteral("tutorial.skip"));
            QTest::qWait(300);
            window->projects()->closeCurrent();
            QTest::qWait(500);
            core::PracticeProject::setFolders({}, {});
        }

        window->showProfilePicker(true);
        QTest::qWait(600);
        save(window, QStringLiteral("16-whos-working"));
        window->leaveProfilePicker();
        QTest::qWait(300);

        // The Projects screen with something on it, then Git not found.
        if (window->projects()) {
            window->projects()->closeCurrent();
            QTest::qWait(500);
            window->projects()->closeCurrent();
            QTest::qWait(800);
        }
        save(window, QStringLiteral("17-projects-with-recent"));
        window->showGitMissing(GitInstallation{});
        QTest::qWait(500);
        save(window, QStringLiteral("18-git-missing"));
        window->allowLeaving();
    }

private:
    struct Person {
        QString name;
        QString email;
    };
    static Person ada() { return {QStringLiteral("Ada Moreno"), QStringLiteral("ada@moonlit.example")}; }
    static Person mert() { return {QStringLiteral("Mert Kaya"), QStringLiteral("mert@moonlit.example")}; }
    static Person lin() { return {QStringLiteral("Lin Chen"), QStringLiteral("lin@moonlit.example")}; }

    /// Saves `window` with the tutorial drawn over it. A grab of the whole window leaves the overlay's
    /// see-through dimming out, so it is painted on afterwards, inside the overlay's mask.
    void saveWithTour(QWidget *window, const QString &name)
    {
        QPixmap picture = window->grab();
        if (auto *overlay = window->findChild<ui::TourOverlay *>(); overlay && overlay->isVisible()) {
            QPixmap layer(overlay->size() * picture.devicePixelRatio());
            layer.setDevicePixelRatio(picture.devicePixelRatio());
            layer.fill(Qt::transparent);
            overlay->render(&layer, QPoint(), QRegion(), QWidget::DrawChildren);
            QPainter painter(&picture);
            const QPoint at = overlay->mapTo(window, QPoint());
            painter.setClipRegion(overlay->mask().translated(at));
            painter.drawPixmap(at, layer);
        }
        QVERIFY2(picture.save(QDir(m_out).filePath(name + QStringLiteral(".png"))), qPrintable(name));
    }

    /// The first child of type `T` under `root` that is showing.
    template <typename T>
    static T *visibleChild(QWidget *root)
    {
        for (T *child : root->findChildren<T *>()) {
            if (child->isVisible())
                return child;
        }
        return nullptr;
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
        QLinearGradient sky(0, 0, 0, 400);
        sky.setColorAt(0, top);
        sky.setColorAt(1, glow);
        painter.fillRect(image.rect(), sky);
        painter.setBrush(QColor(20, 24, 32));
        painter.setPen(Qt::NoPen);
        painter.drawRect(0, 320, 640, 80);
        painter.drawPolygon(QPolygon({QPoint(300, 320), QPoint(340, 320), QPoint(330, 160), QPoint(310, 160)}));
        painter.end();
        const QString path = QDir(root).filePath(relative);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QVERIFY(image.save(path));
    }

    static void runGit(const QString &folder, const QStringList &arguments, const QStringList &environment = {})
    {
        QProcess git;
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

    /// Chooses `path` in whichever file list is showing, as a click would.
    static void pick(QWidget *window, const QString &path)
    {
        for (QTreeView *tree : window->findChildren<QTreeView *>()) {
            auto *model = qobject_cast<FileTreeModel *>(tree->model());
            if (!model || !tree->isVisible())
                continue;
            const QModelIndex index = model->indexForPath(path);
            if (index.isValid()) {
                tree->setCurrentIndex(index);
                tree->scrollTo(index);
            }
        }
        QTest::qWait(1500);
    }

    void shootDialog(QDialog &dialog, const QString &name)
    {
        dialog.show();
        QTest::qWait(700);
        save(&dialog, name);
    }

    /// Pictures every page of a dialog that has a sidebar of pages.
    void shootPages(QDialog &dialog, const QString &name)
    {
        dialog.show();
        QTest::qWait(700);
        auto *nav = dialog.findChild<ui::RailNav *>();
        if (!nav) {
            save(&dialog, name);
            return;
        }
        for (int page = 0; page < 12; ++page) {
            nav->setCurrentIndex(page);
            if (nav->currentIndex() != page)
                break;
            QTest::qWait(400);
            save(&dialog, QStringLiteral("%1-%2").arg(name).arg(page + 1));
        }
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
    int m_modals = 0;
};

QTEST_MAIN(TestUiShots)
#include "tst_uishots.moc"
