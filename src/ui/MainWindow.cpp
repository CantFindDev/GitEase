#include "ui/components/Buttons.h"
#include "ui/theme/Icons.h"
#include "ui/shell/WindowFrame.h"
#include "ui/theme/Theme.h"
#include "ui/dialogs/SampleProjectsDialog.h"
#include "ui/dialogs/ShortcutsDialog.h"
#include "ui/shell/Shortcuts.h"
#include "ui/MainWindow.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"

#include "app/settings/AppSettings.h"
#include "app/settings/RecentReposStore.h"
#include "core/fs/PathUtils.h"
#include "core/parsing/VersionParser.h"
#include "core/process/GitLocator.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/ThemeController.h"
#include "ui/theme/Motion.h"
#include "ui/dialogs/CloneDialog.h"
#include "ui/dialogs/GuideDialog.h"
#include "ui/dialogs/ComponentGalleryDialog.h"
#include "ui/dialogs/IconGalleryDialog.h"
#include "ui/dialogs/LeaveVisitDialog.h"
#include "ui/dialogs/SettingsDialog.h"
#include "ui/pages/GitMissingPage.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/pages/RepositoryTabs.h"
#include "core/resources/ResourcePaths.h"
#include "ui/pages/OnboardingPage.h"
#include "ui/tutorial/TourController.h"
#include "core/tutorial/PracticeProject.h"
#include "core/tutorial/SampleProjects.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/pages/WelcomePage.h"
#include "ui/components/RegionSplit.h"
#include "ui/widgets/AppStatusBar.h"
#include "ui/widgets/ImageCompareView.h"

#include <QSignalBlocker>
#include <QApplication>
#include <QCloseEvent>
#include <QQuickWidget>
#include <QFileDialog>
#include <QDir>
#include <QFileInfo>
#include <QActionGroup>
#include <QMenuBar>
#include <QMessageBox>
#include <QResizeEvent>
#include <QTimer>
#include <QPushButton>
#include <QStackedWidget>
#include <QFile>
#include <QVBoxLayout>
#include "ui/dialogs/ProfileDialog.h"
#include "ui/pages/ProfilePickerPage.h"

#include <QDialogButtonBox>
#include <QTextBrowser>
#include <QTabWidget>
#include <QTabBar>
#include <QPainter>
#include <QStandardPaths>

namespace gitease::ui {

MainWindow::MainWindow(const platform::IPlatform &platform, app::AppSettings &settings,
                       app::RecentReposStore &recentRepos, ThemeController &theme, Connections &connections,
                       QWidget *parent)
    : QMainWindow(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_recentRepos(recentRepos)
    , m_theme(theme)
    , m_connections(connections)
    , m_session(connections.gitHub())
    , m_pages((PresenceTracker::install(settings, qApp), Profile::install(settings, connections, qApp), new QStackedWidget(this)))
    , m_gitMissingPage(new GitMissingPage(m_pages))
    , m_welcomePage(new WelcomePage(connections.gitHub(), m_pages))
    , m_onboarding(new OnboardingPage(connections.gitHub(), m_pages))
    , m_picker(new ProfilePickerPage(m_pages))
    , m_statusBar(new AppStatusBar(this))
{
    setWindowTitle(QStringLiteral("GitEase"));
    resize(960, 640);
    m_entranceSize = size();
    RegionLayouts &layouts = RegionLayouts::instance();
    layouts.setRailHidden(settings.railHidden());
    layouts.setRailOnRight(settings.railOnRight());
    connect(&layouts, &RegionLayouts::railSideChanged, this, [this](bool onRight) { m_settings.setRailOnRight(onRight); });
    layouts.setViewerPinned(settings.viewerPinned());
    connect(&layouts, &RegionLayouts::railHiddenChanged, this, [this](bool hidden) { m_settings.setRailHidden(hidden); });
    connect(&layouts, &RegionLayouts::viewerPinnedChanged, this, [this](bool pinned) { m_settings.setViewerPinned(pinned); });
    layouts.setRailSectionsFolded(settings.railSectionsFolded());
    connect(&layouts, &RegionLayouts::railSectionsFoldedChanged, this, [this](bool folded) { m_settings.setRailSectionsFolded(folded); });
    ImageBackdrop &backdrop = ImageBackdrop::instance();
    backdrop.setKind(ImageBackdrop::fromName(settings.imageBackdrop()));
    connect(&backdrop, &ImageBackdrop::changed, this,
            [this, &backdrop] { m_settings.setImageBackdrop(ImageBackdrop::nameOf(backdrop.kind())); });

    m_pages->addWidget(m_gitMissingPage);
    m_pages->addWidget(m_welcomePage);
    m_pages->addWidget(m_onboarding);
    m_pages->addWidget(m_picker);
    connect(m_picker, &ProfilePickerPage::chosen, this, &MainWindow::profileChosen);
    connect(m_picker, &ProfilePickerPage::backRequested, this, &MainWindow::leaveProfilePicker);
    connect(m_picker, &ProfilePickerPage::addRequested, this, [this] { ProfileDialog(m_session, QString(), this).exec(); });
    connect(m_picker, &ProfilePickerPage::editRequested, this, [this](const QString &id) { ProfileDialog(m_session, id, this).exec(); });
    connect(m_onboarding, &OnboardingPage::finished, this, &MainWindow::finishOnboarding);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this] {
        const QWidget *page = m_pages->currentWidget();
        m_statusBar->setVisible(page != m_onboarding && page != m_picker && page != m_gitMissingPage);
        fitToPage();
    });
    // A project of your own opened from the first introduction asks about the tutorial once it is open.
    connect(m_onboarding, &OnboardingPage::openFolderRequested, this, [this] {
        m_offerTutorial = m_onboarding->tutorialOffered();
        chooseFolder();
    });
    connect(m_onboarding, &OnboardingPage::downloadRequested, this, [this] {
        m_offerTutorial = m_onboarding->tutorialOffered();
        downloadProject();
    });
    connect(m_onboarding, &OnboardingPage::practiceRequested, this, &MainWindow::startTutorial);
    // On the first start the introduction leads into the tutorial, which comes once it is over.
    m_onboarding->setTutorialOffered(!m_settings.onboardingDone());
    setCentralWidget(m_pages);
    setStatusBar(m_statusBar);
    m_statusBar->hide();

    // The 3D preview draws through the GPU, and the first time such a widget appears Qt switches
    // the whole window over to GPU compositing, which redraws everything in a visible flash. A
    // hidden one present from the start means the window is created that way and never switches.
    auto *gpuCompositing = new QQuickWidget(this);
    gpuCompositing->setAttribute(Qt::WA_DontShowOnScreen);
    gpuCompositing->hide();

    connect(m_gitMissingPage, &GitMissingPage::checkAgainRequested, this, &MainWindow::checkForGitRequested);
    connect(m_welcomePage, &WelcomePage::openFolderRequested, this, &MainWindow::chooseFolder);
    connect(m_welcomePage, &WelcomePage::downloadRequested, this, &MainWindow::downloadProject);
    connect(m_welcomePage, &WelcomePage::recentProjectChosen, this, &MainWindow::inspectAndOpen);
    // A folder dragged onto the window opens it, and a project can be taken off the list without
    // opening it first (docs/07).
    connect(m_welcomePage, &WelcomePage::folderDropped, this, &MainWindow::inspectAndOpen);
    connect(m_welcomePage, &WelcomePage::recentProjectShowFolder, this, [this](const QString &folder) { m_platform.revealInFileManager(folder); });
    connect(m_welcomePage, &WelcomePage::recentProjectRemoved, this, [this](const QString &folder) {
        m_recentRepos.remove(folder);
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    });
    connect(m_welcomePage, &WelcomePage::guideRequested, this, [this] { GuideDialog(this).exec(); });

    // Pick up changes made in other programs whenever the user comes back to GitEase.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState appState) {
        if (appState == Qt::ApplicationActive)
            refreshStatus(false);
    });

    createMenus();
    if (m_platform.usesCustomTitleBar()) {
        WindowFrame::install(this, m_platform);
        WindowFrame::installOnDialogs(m_platform);
        setContentsMargins(1, 1, 1, 1);
    }
    showSearchingForGit();
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    QMainWindow::paintEvent(event);
    if (!windowFlags().testFlag(Qt::FramelessWindowHint) || isMaximized() || isFullScreen())
        return;
    QPainter painter(this);
    painter.setPen(themeColor(QStringLiteral("color.line.subtle")));
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    // Zooming or unzooming it by hand is a choice of size the window keeps from then on.
    if (event->type() == QEvent::WindowStateChange && isVisible() && !sizingItself()) {
        m_sizeChosen = true;
        m_autoMaximized = false;
    }
    // Zoomed, the window has no edge to draw or grab.
    if (event->type() == QEvent::WindowStateChange && windowFlags().testFlag(Qt::FramelessWindowHint)) {
        const int edge = isMaximized() || isFullScreen() ? 0 : 1;
        setContentsMargins(edge, edge, edge, edge);
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (QWidget::windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized))
        return;
    if (!isVisible() || sizingItself())
        m_entranceSize = size(); // GitEase's own size: the first one, a remembered one, or back from filling the screen
    else if (size() != m_entranceSize)
        m_sizeChosen = true;
}

bool MainWindow::sizingItself() const
{
    // Long enough for the zoom animation and the window system's last resize to arrive.
    constexpr int kSizingMs = 1000;
    return m_sizingItself.isValid() && m_sizingItself.elapsed() < kSizingMs;
}

void MainWindow::fitToPage()
{
    if (m_sizeChosen)
        return;
    const bool project = m_projects && m_pages->currentWidget() == m_projects;
    if (project && !(QWidget::windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen))) {
        m_sizingItself.start();
        m_autoMaximized = true;
        setWindowState((QWidget::windowState() & ~Qt::WindowMinimized) | Qt::WindowMaximized);
    } else if (!project && m_autoMaximized) {
        m_sizingItself.start();
        m_autoMaximized = false;
        setWindowState(QWidget::windowState() & ~Qt::WindowMaximized);
    }
}

void MainWindow::offerTutorial()
{
    m_onboarding->setTutorialOffered(false);
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("tutorial.offer.title")),
                    core::L(QStringLiteral("tutorial.offer.body")), QMessageBox::NoButton, this);
    QPushButton *later = box.addButton(core::L(QStringLiteral("tutorial.offer.later")), QMessageBox::RejectRole);
    QPushButton *start = box.addButton(core::L(QStringLiteral("tutorial.offer.start")), QMessageBox::AcceptRole);
    box.setDefaultButton(start);
    box.setEscapeButton(later);
    box.exec();
    if (box.clickedButton() == start)
        startTutorial();
}

void MainWindow::createMenus()
{
#ifdef Q_OS_MACOS
    const auto topMenu = [this](const QString &title) { return menuBar()->addMenu(title); };
#else
    auto *mainMenu = new QMenu(this);
    mainMenu->setAccessibleName(core::L(QStringLiteral("menu.mainMenu")));
    auto *menuCorner = new QWidget(menuBar());
    auto *menuCornerLayout = new QHBoxLayout(menuCorner);
    menuCornerLayout->setContentsMargins(themeSpace(QStringLiteral("sm")), 0, 0, 0);
    auto *menuButton = new IconButton(QStringLiteral("menu"), core::L(QStringLiteral("menu.mainMenu")), menuCorner, false);
    menuCornerLayout->addWidget(menuButton);
    connect(menuButton, &QToolButton::clicked, this, [mainMenu, menuButton] {
        mainMenu->popup(menuButton->mapToGlobal(QPoint(0, menuButton->height())));
    });
    menuBar()->setCornerWidget(menuCorner, Qt::TopLeftCorner);
    const auto topMenu = [mainMenu](const QString &title) { return mainMenu->addMenu(title); };
#endif
    QMenu *projectMenu = topMenu(core::L(QStringLiteral("menu.projectMenu")));

    m_openAction = projectMenu->addAction(core::L(QStringLiteral("menu.openProjectFolderMoreMenu")), QKeySequence::Open, this,
                                          &MainWindow::chooseFolder);
    m_downloadAction = projectMenu->addAction(core::L(QStringLiteral("menu.downloadProjectMoreMenu")), this, &MainWindow::downloadProject);
    m_recentMenu = projectMenu->addMenu(core::L(QStringLiteral("menu.openRecentMenu")));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::updateRecentMenu);
    m_closeAction = projectMenu->addAction(core::L(QStringLiteral("menu.closeProjectMenu")), QKeySequence::Close, this,
                                           &MainWindow::closeProject);
    projectMenu->addSeparator();
    // The project in front's own settings, in the Project menu on every system.
    m_projectSettingsAction = projectMenu->addAction(core::L(QStringLiteral("menu.projectSettingsMoreMenu")), this, [this] {
        if (RepositoryPage *page = m_projects ? m_projects->currentPage() : nullptr)
            page->openProjectSettings();
    });
    m_projectSettingsAction->setMenuRole(QAction::NoRole);

    QMenu *viewMenu = topMenu(core::L(QStringLiteral("menu.viewMenu")));
    m_refreshAction = viewMenu->addAction(core::L(QStringLiteral("menu.refreshMenu")), QKeySequence::Refresh, this,
                                          [this] { refreshStatus(true); });
    // The layout only ever moves what a screen already has (docs/07, strict layout): these put the
    // Content Viewer on one side of every screen that has one, or put everything back. Placing the
    // viewer pins it, since a floating viewer has no side.
    m_layoutMenu = viewMenu->addMenu(core::L(QStringLiteral("menu.layoutMenu")));
    const auto placeViewers = [this](const QString &label, core::RegionSlot slot) {
        m_layoutMenu->addAction(label, this, [slot] {
            RegionLayouts::instance().setViewerPinned(true);
            emit RegionLayouts::instance().placeAll(slot);
        });
    };
    placeViewers(core::L(QStringLiteral("menu.viewerRightMenu")), core::RegionSlot::Right);
    placeViewers(core::L(QStringLiteral("menu.viewerBottomMenu")), core::RegionSlot::Bottom);
    placeViewers(core::L(QStringLiteral("menu.viewerLeftMenu")), core::RegionSlot::Left);
    m_layoutMenu->addSeparator();
    // Where the timeline rail sits, the same in every window and project.
    QAction *railRight = m_layoutMenu->addAction(core::L(QStringLiteral("menu.railRightMenu")));
    railRight->setCheckable(true);
    railRight->setChecked(RegionLayouts::instance().railOnRight());
    connect(railRight, &QAction::toggled, this, [](bool onRight) { RegionLayouts::instance().setRailOnRight(onRight); });
    connect(&RegionLayouts::instance(), &RegionLayouts::railSideChanged, railRight, [railRight](bool onRight) {
        const QSignalBlocker quiet(railRight);
        railRight->setChecked(onRight);
    });
    m_layoutMenu->addAction(core::L(QStringLiteral("menu.viewerLeftRailRightMenu")), this, [] {
        RegionLayouts::instance().setViewerPinned(true);
        emit RegionLayouts::instance().placeAll(core::RegionSlot::Left);
        RegionLayouts::instance().setRailOnRight(true);
    });
    m_layoutMenu->addSeparator();
    m_layoutMenu->addAction(core::L(QStringLiteral("menu.resetLayoutMenu")), this, [this] {
        m_settings.forgetRegionArrangements();
        emit RegionLayouts::instance().resetAll();
        RegionLayouts::instance().setRailOnRight(false);
    });

    viewMenu->addSeparator();
    // Moving between open projects without reaching for the mouse.
    m_nextProjectAction = viewMenu->addAction(core::L(QStringLiteral("menu.nextProjectMenu")),
                                              QKeySequence(Qt::CTRL | Qt::Key_Tab), this,
                                              [this] { stepThroughProjects(1); });
    m_previousProjectAction = viewMenu->addAction(core::L(QStringLiteral("menu.previousProjectMenu")),
                                                  QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), this,
                                                  [this] { stepThroughProjects(-1); });

    // The project in front's actions (docs/15); Advanced mode only, like the Git console.
    m_actionsMenu = topMenu(core::L(QStringLiteral("menu.actionsMenu")));
    connect(m_actionsMenu, &QMenu::aboutToShow, this, [this] {
        m_actionsMenu->clear();
        if (RepositoryPage *page = m_projects ? m_projects->currentPage() : nullptr)
            page->fillActionsMenu(*m_actionsMenu);
    });
    QMenu *helpMenu = topMenu(core::L(QStringLiteral("menu.helpMenu")));
    // Somewhere to send a person when something went wrong: the log is the first thing worth
    // looking at, and it is no use if nobody can find it (docs/10).
    QAction *logsAction = helpMenu->addAction(core::L(QStringLiteral("menu.showLogsMenu")), this, [this] {
        const QString folder = core::Log::folder();
        if (folder.isEmpty()) {
            QMessageBox::information(this, core::L(QStringLiteral("menu.noLogTitle")),
                                     core::L(QStringLiteral("menu.noLogBody")));
            return;
        }
        m_platform.revealInFileManager(core::Log::currentFile());
    });
    logsAction->setToolTip(core::L(QStringLiteral("menu.showLogsHint")));
    QAction *introAction = helpMenu->addAction(core::L(QStringLiteral("menu.introductionMenu")), this, &MainWindow::showOnboarding);
    introAction->setToolTip(core::L(QStringLiteral("menu.introductionHint")));
    QAction *tutorialAction = helpMenu->addAction(core::L(QStringLiteral("menu.tutorialMenu")), this, &MainWindow::startTutorial);
    tutorialAction->setToolTip(core::L(QStringLiteral("menu.tutorialHint")));
    QAction *samplesAction = helpMenu->addAction(core::L(QStringLiteral("menu.samplesMenu")), this, &MainWindow::openSampleProjects);
    samplesAction->setToolTip(core::L(QStringLiteral("menu.samplesHint")));
    QAction *keysAction = helpMenu->addAction(core::L(QStringLiteral("menu.shortcutsMenu")), this, [this] { ShortcutsDialog(this).exec(); });
    keysAction->setToolTip(Shortcuts::tip(core::L(QStringLiteral("menu.shortcutsHint")), QStringLiteral("shortcuts")));
#ifndef NDEBUG
    // Debug builds only: every icon the registry knows, with its name, so one can be picked by
    // looking rather than by guessing (docs/09).
    helpMenu->addAction(core::L(QStringLiteral("menu.showIconsMenu")), this, [this] {
        IconGalleryDialog(this).exec();
    });
    // ...and every Studio component in every state, to judge the design system by eye (docs/ui/07 §8).
    helpMenu->addAction(core::L(QStringLiteral("menu.showComponentsMenu")), this, [this] {
        ComponentGalleryDialog(this).exec();
    });
#endif
    helpMenu->addSeparator();
    QAction *aboutAction = helpMenu->addAction(core::L(QStringLiteral("menu.aboutGiteaseMenu")), this, &MainWindow::showAbout);
    aboutAction->setMenuRole(QAction::AboutRole);
    QAction *aboutQtAction = helpMenu->addAction(core::L(QStringLiteral("menu.aboutQtMenu")), qApp, &QApplication::aboutQt);
    aboutQtAction->setMenuRole(QAction::AboutQtRole);

#ifdef Q_OS_MACOS
    QMenu *appMenu = projectMenu;
#else
    QMenu *appMenu = mainMenu;
    appMenu->addSeparator();
#endif
    QAction *settingsAction = appMenu->addAction(core::L(QStringLiteral("menu.settingsMoreMenu")), QKeySequence::Preferences, this,
                                                 &MainWindow::showSettings);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    QAction *switchProfile = appMenu->addAction(core::L(QStringLiteral("profiles.switchMore")), this, [] { Profile::instance().requestPicker(); });
    switchProfile->setToolTip(core::L(QStringLiteral("profiles.switchHint")));
    switchProfile->setMenuRole(QAction::ApplicationSpecificRole);
    appMenu->addSeparator();
    QAction *quitAction = appMenu->addAction(core::L(QStringLiteral("menu.quitMenu")), QKeySequence::Quit, this, &MainWindow::quitRequested);
    quitAction->setMenuRole(QAction::QuitRole);

#ifndef Q_OS_MACOS
    QList<QMenu *> menus{mainMenu};
    while (!menus.isEmpty()) {
        QMenu *menu = menus.takeFirst();
        for (QAction *action : menu->actions()) {
            if (action->menu())
                menus.append(action->menu());
            else if (!action->shortcut().isEmpty())
                addAction(action);
        }
    }
#endif
    updateActions();
}

void MainWindow::updateActions()
{
    const bool haveGit = m_backend != nullptr;
    core::IGitBackend *current = m_projects ? m_projects->currentBackend() : nullptr;
    const bool repoOpen = current && current->state()->isOpen();
    m_openAction->setEnabled(haveGit);
    m_downloadAction->setEnabled(haveGit);
    m_recentMenu->setEnabled(haveGit);
    m_closeAction->setEnabled(repoOpen);
    m_projectSettingsAction->setEnabled(repoOpen);
    m_actionsMenu->menuAction()->setVisible(repoOpen && m_settings.advancedMode());
    m_refreshAction->setEnabled(repoOpen);
    m_layoutMenu->setEnabled(repoOpen);

    const bool severalProjects = m_projects && m_projects->count() > 1;
    if (m_nextProjectAction)
        m_nextProjectAction->setEnabled(severalProjects);
    if (m_previousProjectAction)
        m_previousProjectAction->setEnabled(severalProjects);
}

void MainWindow::updateRecentMenu()
{
    m_recentMenu->clear();
    const QStringList recent = m_recentRepos.existingEntries();
    for (const QString &folder : recent) {
        QAction *action = m_recentMenu->addAction(core::PathUtils::displayPath(folder));
        connect(action, &QAction::triggered, this, [this, folder] { inspectAndOpen(folder); });
    }
    if (recent.isEmpty())
        m_recentMenu->addAction(core::L(QStringLiteral("menu.noRecentProjects")))->setEnabled(false);
}

void MainWindow::showSearchingForGit()
{
    m_gitMissingPage->showSearching();
    if (!m_picking)
        m_pages->setCurrentWidget(m_gitMissingPage);
}

void MainWindow::showGitMissing(const core::GitInstallation &installation)
{
    if (installation.status == core::GitInstallation::Status::TooOld)
        m_gitMissingPage->showTooOld(m_platform.gitInstallHelp(), installation.gitVersion.toString(),
                                     core::kMinimumGitVersion.toString());
    else
        m_gitMissingPage->showMissing(m_platform.gitInstallHelp());
    m_pages->setCurrentWidget(m_gitMissingPage);
}

void MainWindow::setBackend(core::IGitBackend *scratch, std::function<core::IGitBackend *(QObject *)> makeBackend)
{
    Q_ASSERT(!m_backend);
    m_backend = scratch;
    m_makeBackend = std::move(makeBackend);

    // One backend per project tab: two projects never share an operation queue, so a slow sync in
    // one leaves the other usable (docs/07).
    m_projects = new RepositoryTabs(m_makeBackend, m_platform, m_session, m_settings, m_pages);
    // The empty part of the tab strip moves the window too, like the rest of a title bar.
    if (auto *tabs = m_projects->findChild<QTabWidget *>()) {
        WindowFrame::addDragArea(tabs->tabBar(), [bar = tabs->tabBar()](const QPoint &position) { return bar->tabAt(position) < 0; });
        WindowFrame::addDragArea(tabs, [tabs](const QPoint &position) {
            const QRect strip(0, 0, tabs->width(), tabs->tabBar()->height());
            const QWidget *corner = tabs->cornerWidget(Qt::TopRightCorner);
            return strip.contains(position) && !tabs->tabBar()->geometry().contains(position)
                && !(corner && corner->geometry().contains(position));
        });
    }
    m_pages->addWidget(m_projects);

    connect(m_projects, &RepositoryTabs::currentProjectChanged, this, &MainWindow::followCurrentProject);
    connect(m_projects, &RepositoryTabs::openProjectsChanged, this, &MainWindow::rememberOpenProjects);
    connect(m_projects, &RepositoryTabs::newTabRequested, this, [this] {
        auto *welcome = new WelcomePage(m_session);
        connect(welcome, &WelcomePage::openFolderRequested, this, &MainWindow::chooseFolder);
        connect(welcome, &WelcomePage::downloadRequested, this, &MainWindow::downloadProject);
        connect(welcome, &WelcomePage::recentProjectChosen, this, &MainWindow::inspectAndOpen);
        connect(welcome, &WelcomePage::folderDropped, this, &MainWindow::inspectAndOpen);
        connect(welcome, &WelcomePage::recentProjectShowFolder, this, [this](const QString &folder) { m_platform.revealInFileManager(folder); });
        connect(welcome, &WelcomePage::recentProjectRemoved, this, [this, welcome](const QString &folder) {
            m_recentRepos.remove(folder);
            welcome->setRecentProjects(m_recentRepos.existingProjects());
            m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        });
        connect(welcome, &WelcomePage::guideRequested, this, [this] { GuideDialog(this).exec(); });
        welcome->setRecentProjects(m_recentRepos.existingProjects());
        m_projects->showWelcomeTab(welcome);
    });
    connect(m_projects, &RepositoryTabs::projectOpened, this, [this](const QString &root) {
        if (!core::PracticeProject::isPractice(root))
            m_recentRepos.add(root); // the practice project is gone once closed: never a recent one
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        m_pages->setCurrentWidget(m_projects);
        updateActions();
        if (!m_tutorialRoot.isEmpty() && QDir::cleanPath(root) == m_tutorialRoot
            && (!m_tour || !m_tour->isRunning()))
            beginTour(m_tutorialRoot);
        else if (std::exchange(m_offerTutorial, false))
            QTimer::singleShot(0, this, &MainWindow::offerTutorial); // once the project is on screen
    });
    connect(m_projects, &RepositoryTabs::projectClosed, this, [this](const QString &root) {
        if (core::PracticeProject::isPractice(root))
            discardPractice(QDir::cleanPath(root));
    });
    connect(m_projects, &RepositoryTabs::emptied, this, [this] { emit emptied(this); });
    connect(m_projects, &RepositoryTabs::showFolderRequested, this, [this](const QString &root) { m_platform.revealInFileManager(root); });
    connect(m_projects, &RepositoryTabs::tearOffRequested, this, [this](int index, const QPoint &where) {
        emit tearOffRequested(this, index, where);
    });
    connect(m_projects, &RepositoryTabs::lastTabClosed, this, [this] {
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        m_pages->setCurrentWidget(m_welcomePage);
        updateActions();
    });

    // So GitEase can tell the user's own reservations from other people's.
    connect(&m_connections, &Connections::changed, this, [this] {
        m_backend->setOnlineAccount(onlineLoginFor(*m_backend));
        if (core::IGitBackend *current = m_projects->currentBackend())
            current->setOnlineAccount(onlineLoginFor(*current));
    });
    m_backend->setOnlineAccount(onlineLoginFor(*m_backend));

    // Every sentence in the repository screens is read once, when they are built. Changing the
    // wording set therefore means building them again, which is cheap and happens almost never.
    connect(&core::Localization::instance(), &core::Localization::changed, this,
            &MainWindow::rebuildRepositoryPage);

    m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    m_onboarding->setBackend(m_backend);
    if (!m_picking)
        m_pages->setCurrentWidget(m_settings.onboardingDone() ? static_cast<QWidget *>(m_welcomePage) : m_onboarding);
    updateActions();
}

void MainWindow::showProfilePicker(bool canGoBack)
{
    m_picking = true;
    m_picker->refresh(canGoBack);
    m_pages->setCurrentWidget(m_picker);
}

void MainWindow::leaveProfilePicker()
{
    m_picking = false;
    if (!m_backend) {
        showSearchingForGit();
        return;
    }
    const bool projectsOpen = m_projects && m_projects->currentBackend();
    m_pages->setCurrentWidget(projectsOpen ? static_cast<QWidget *>(m_projects)
                              : m_settings.onboardingDone() ? static_cast<QWidget *>(m_welcomePage) : m_onboarding);
    updateActions();
}

void MainWindow::showOnboarding()
{
    // Shown again from Help it is only the introduction; the tutorial has its own menu item.
    m_onboarding->setTutorialOffered(!m_settings.onboardingDone());
    m_onboarding->restart();
    m_pages->setCurrentWidget(m_onboarding);
    updateActions();
}

TourController *MainWindow::makeTour(const core::PracticeProject &project)
{
    auto *tour = new TourController(m_pages, project, this);
    connect(tour, &TourController::practiceRequested, this, [this] {
        if (m_projects->openRoots().contains(m_tutorialRoot))
            m_projects->openProject(m_tutorialRoot);
    });
    connect(tour, &TourController::stopped, this, [this] { m_onboarding->setTutorialOffered(false); });
    tour->setAdvancedMode(m_settings.advancedMode());
    return tour;
}

void MainWindow::startTutorial()
{
    makePracticeProject();
}

void MainWindow::makePracticeProject()
{
    if (!m_backend || !m_projects)
        return;
    const std::optional<core::PracticeProject> project = core::PracticeProject::shipped(core::Localization::instance().language());
    if (!project) {
        QMessageBox::warning(this, core::L(QStringLiteral("tutorial.name")), core::L(QStringLiteral("tutorial.makeFailed")));
        return;
    }
    QString folder = QDir::cleanPath(core::PracticeProject::defaultFolder());
    // The tutorial always starts in a fresh practice project: one left from before is deleted first.
    if (core::PracticeProject::isPractice(folder)) {
        if (m_tour)
            m_tour->stop();
        if (m_projects->openRoots().contains(folder)) {
            m_projects->openProject(folder);
            m_projects->closeCurrent();
            if (m_projects->openRoots().contains(folder))
                return; // the person kept it open
            // Its backend goes on the next turn of the event loop; then the folder can go.
            QTimer::singleShot(0, this, [this] { makePracticeProject(); });
            return;
        }
        m_recentRepos.remove(folder);
        if (!core::PracticeProject::discard(folder)) {
            QMessageBox::warning(this, core::L(QStringLiteral("tutorial.name")), core::L(QStringLiteral("tutorial.makeFailed")));
            return;
        }
    } else {
        const QString first = folder;
        for (int number = 2; QFileInfo::exists(folder); ++number)
            folder = first + QLatin1Char(' ') + QString::number(number);
    }
    whenSucceeded(this, m_backend->makePracticeProject(*project, folder, core::PracticeProject::onlineFolder(), true),
                  [this, folder] { openTutorialProject(folder); });
}

void MainWindow::openSampleProjects()
{
    if (!m_backend || !m_projects)
        return;
    SampleProjectsDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted || dialog.chosen().isEmpty())
        return;
    for (const core::SampleProject &sample : core::SampleProject::shipped(core::Localization::instance().language())) {
        if (sample.id != dialog.chosen())
            continue;
        const QString folder = core::SampleProject::freeFolderFor(sample);
        whenSucceeded(this, m_backend->makePracticeProject(sample.project, folder, core::SampleProject::onlineFolderFor(sample), false),
                      [this, folder] { openRepository(folder); });
        return;
    }
}

void MainWindow::discardPractice(const QString &root, int tries)
{
    m_recentRepos.remove(root);
    m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    // After the tab's backend, which goes later, has stopped its git.
    QTimer::singleShot(300, this, [this, root, tries] {
        if (!core::PracticeProject::discard(root) && tries > 1)
            discardPractice(root, tries - 1);
    });
}

void MainWindow::openTutorialProject(const QString &folder)
{
    m_tutorialRoot = QDir::cleanPath(folder);
    if (m_projects->openRoots().contains(m_tutorialRoot)) {
        m_projects->openProject(m_tutorialRoot);
        m_pages->setCurrentWidget(m_projects);
        beginTour(m_tutorialRoot);
        return;
    }
    openRepository(m_tutorialRoot);
}

void MainWindow::beginTour(const QString &root)
{
    RepositoryPage *page = m_projects->currentPage();
    if (!page || QDir::cleanPath(m_projects->currentRoot()) != root)
        return;
    const std::optional<core::PracticeProject> project = core::PracticeProject::shipped(core::Localization::instance().language());
    if (!project)
        return;
    delete m_tour;
    m_tour = makeTour(*project);
    m_tour->start(page, &page->backend());
}

void MainWindow::finishOnboarding()
{
    m_settings.setOnboardingDone(true);
    const bool projectsOpen = m_projects && m_projects->currentBackend();
    m_pages->setCurrentWidget(projectsOpen ? static_cast<QWidget *>(m_projects) : m_welcomePage);
    updateActions();
}

void MainWindow::restoreProjects(const QStringList &roots, int active)
{
    if (!m_projects)
        return;
    // A practice project left open when GitEase quit is deleted rather than opened without its tutorial.
    QStringList kept;
    for (const QString &root : roots) {
        if (core::PracticeProject::isPractice(root))
            discardPractice(QDir::cleanPath(root));
        else
            kept.append(root);
    }
    m_projects->restore(kept, kept.size() == roots.size() ? active : 0);
}

app::WindowState MainWindow::windowState() const
{
    app::WindowState state;
    if (m_projects) {
        state.roots = m_projects->openRoots();
        state.active = m_projects->activeIndex();
    }
    state.geometry = saveGeometry();
    return state;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_leaveConfirmed && m_projects) {
        const QList<core::IGitBackend *> visiting = m_projects->visitingProjects();
        if (!visiting.isEmpty()) {
            event->ignore();
            confirmLeavingVisits(this, visiting, Leaving::Close, [this] {
                m_leaveConfirmed = true;
                close();
            });
            return;
        }
    }
    m_leaveConfirmed = false;
    emit closing(this);
    QMainWindow::closeEvent(event);
}

void MainWindow::followCurrentProject(core::IGitBackend *backend)
{
    // The status bar, the title and the menus all describe one project: whichever tab is in front.
    for (const QMetaObject::Connection &connection : m_currentProject)
        disconnect(connection);
    m_currentProject.clear();

    if (!backend) {
        m_statusBar->clearRepository();
        setWindowTitle(QStringLiteral("GitEase"));
        updateActions();
        return;
    }

    core::RepositoryState *state = backend->state();
    m_currentProject.append(connect(state, &core::RepositoryState::statusChanged, this,
                                    [this, state] { m_statusBar->showRepositoryStatus(state->status(), m_settings.advancedMode()); }));
    m_currentProject.append(connect(state, &core::RepositoryState::locksChanged, this,
                                    [this, state] { m_statusBar->showLocks(state->locks()); }));
    m_currentProject.append(connect(state, &core::RepositoryState::presenceChanged, this,
                                    [this, state] { m_statusBar->showPresence(state->presence()); }));

    core::OperationQueue *queue = backend->queue();
    m_currentProject.append(connect(queue, &core::OperationQueue::operationStarted, this,
                                    [this](core::GitOperation *operation) {
                                        if (operation->isBackground())
                                            return;
                                        m_statusBar->setBusy(true, operation->description());
                                        connect(operation, &core::GitOperation::stageChanged, m_statusBar,
                                                [this](const QString &stage, int count) {
                                                    m_statusBar->setBusy(true, stageText(stage, count));
                                                });
                                    }));
    m_currentProject.append(connect(queue, &core::OperationQueue::busyChanged, this, [this](bool busy) {
        if (!busy)
            m_statusBar->setBusy(false);
    }));

    backend->setOnlineAccount(onlineLoginFor(*backend));
    if (state->hasStatus())
        m_statusBar->showRepositoryStatus(state->status(), m_settings.advancedMode());
    m_statusBar->showLocks(state->locks());
    m_statusBar->showPresence(state->presence());
    if (state->isOpen()) {
        setWindowTitle(core::L(QStringLiteral("menu.fileGitease"),
                               {{QStringLiteral("file"), QFileInfo(state->root()).fileName()}}));
    }
    updateActions();
}

void MainWindow::stepThroughProjects(int step)
{
    if (m_projects)
        m_projects->stepThrough(step);
}

void MainWindow::rememberOpenProjects()
{
    if (!m_projects)
        return;
    emit openProjectsChanged();
}

void MainWindow::rebuildRepositoryPage()
{
    if (m_projects)
        m_projects->rebuildPages();
}

void MainWindow::chooseFolder()
{
    if (!m_backend)
        return;
    const QString start = m_backend->state()->isOpen()
        ? QFileInfo(m_backend->state()->root()).absolutePath()
        : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString folder = QFileDialog::getExistingDirectory(this, core::L(QStringLiteral("menu.chooseProjectFolder")), start);
    if (!folder.isEmpty())
        inspectAndOpen(folder);
}

void MainWindow::downloadProject()
{
    if (!m_backend)
        return;
    CloneDialog dialog(*m_backend, m_connections, m_settings, this);
    if (dialog.exec() == QDialog::Accepted && !dialog.downloadedFolder().isEmpty())
        openRepository(dialog.downloadedFolder());
}

void MainWindow::inspectAndOpen(const QString &folder)
{
    if (!m_backend)
        return;
    auto *operation = m_backend->inspectFolder(folder, [this](const core::FolderInspection &inspection) {
        // May show dialogs, so leave the git callback first.
        QMetaObject::invokeMethod(this, [this, inspection] { handleInspection(inspection); },
                                  Qt::QueuedConnection);
    });
    ui::whenSucceeded(this, operation, [] {});
}

void MainWindow::handleInspection(const core::FolderInspection &inspection)
{
    using Kind = core::FolderInspection::Kind;
    const QString shownFolder = core::PathUtils::displayPath(inspection.folder);

    switch (inspection.kind) {
    case Kind::RepositoryRoot:
        openRepository(inspection.folder);
        break;

    case Kind::InsideRepository: {
        QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("menu.folderPartBiggerProject")),
                        core::L(QStringLiteral("menu.folderInsideProjectFileGiteaseWorks"), {{QStringLiteral("folder"), shownFolder}, {QStringLiteral("file"), core::PathUtils::displayPath(inspection.repositoryRoot)}}),
                        QMessageBox::Cancel, this);
        QPushButton *open = box.addButton(core::L(QStringLiteral("menu.openWholeProject")), QMessageBox::AcceptRole);
        box.setDefaultButton(open);
        box.exec();
        if (box.clickedButton() == open)
            openRepository(inspection.repositoryRoot);
        break;
    }

    case Kind::NotRepository:
        offerToStartTracking(inspection.folder);
        break;

    case Kind::Unsupported:
        QMessageBox::information(this, core::L(QStringLiteral("menu.giteaseCantOpenFolder")),
                                 core::L(QStringLiteral("menu.folderHoldsGitsInternalDataRather"), {{QStringLiteral("folder"), shownFolder}}));
        break;

    case Kind::Missing:
        m_recentRepos.remove(inspection.folder);
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        QMessageBox::information(this, core::L(QStringLiteral("menu.folderNotFound")),
                                 core::L(QStringLiteral("menu.folderDoesntExistAnymoreMayHave"), {{QStringLiteral("folder"), shownFolder}}));
        break;
    }
}

void MainWindow::offerToStartTracking(const QString &folder)
{
    const QFileInfo info(folder);
    const QFileInfo home(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    if (info.isRoot() || info == home) {
        QMessageBox::information(this, core::L(QStringLiteral("menu.folderTooBigTrack")),
                                 core::L(QStringLiteral("menu.chooseFolderOneSpecificProjectInside")));
        return;
    }

    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("menu.startTrackingFolderQuestion")),
                    core::L(QStringLiteral("menu.giteaseIsntKeepingSnapshotsFileYet"), {{QStringLiteral("file"), core::PathUtils::displayPath(folder)}}),
                    QMessageBox::Cancel, this);
    QPushButton *track = box.addButton(core::L(QStringLiteral("menu.startTracking")), QMessageBox::AcceptRole);
    box.setDefaultButton(track);
    box.exec();
    if (box.clickedButton() != track)
        return;

    ui::whenSucceeded(this, m_backend->createRepository(folder), [this, folder] { openRepository(folder); });
}

void MainWindow::openRepository(const QString &root)
{
    // A project is a tab: opening one that is already open brings its tab to the front.
    if (m_projects)
        m_projects->openProject(root);
}

void MainWindow::closeProject()
{
    if (m_projects)
        m_projects->closeCurrent();
}

void MainWindow::refreshStatus(bool userRequested)
{
    core::IGitBackend *backend = m_projects ? m_projects->currentBackend() : nullptr;
    if (!backend || !backend->state()->isOpen())
        return;
    core::GitOperation *operation = backend->refreshStatus();
    if (userRequested) {
        ui::whenSucceeded(this, operation, [] {});
        return;
    }
    // Automatic refreshes shouldn't interrupt with dialogs; mention problems in the status bar.
    connect(operation, &core::GitOperation::finished, this, [this, operation] {
        if (operation->error().isError())
            m_statusBar->showMessage(operation->error().title(), 8000);
    });
}

void MainWindow::showSettings()
{
    SettingsDialog dialog(m_settings, this);
    connect(&dialog, &SettingsDialog::themeModeChanged, this, [this](app::ThemeMode mode) {
        m_settings.setThemeMode(mode);
        m_settings.setCustomTheme({});
        m_theme.apply(mode);
    });
    connect(&dialog, &SettingsDialog::customThemeChanged, this, [this](const QString &id) {
        m_settings.setCustomTheme(id);
        m_theme.apply(m_settings.themeMode(), id);
    });
    connect(&dialog, &SettingsDialog::animationModeChanged, this, [this](app::AnimationMode mode) {
        m_settings.setAnimationMode(mode);
        Motion::setEnabled(mode == app::AnimationMode::Always
                           || (mode == app::AnimationMode::System && !m_platform.prefersReducedMotion()));
    });
    connect(&dialog, &SettingsDialog::wordingChanged, this, [this] {
        // Reloading the wording makes every screen re-read its sentences, because they all listen
        // for it (that is what the hot reload in debug builds already does).
        const QString language = m_settings.language();
        core::Localization::instance().load(language, m_settings.gitWording());
    });
    connect(&dialog, &SettingsDialog::advancedModeChanged, this, [this](bool advanced) {
        if (m_projects)
            m_projects->setAdvancedMode(advanced);
        if (m_tour)
            m_tour->setAdvancedMode(advanced);
        updateActions(); // the Actions menu comes and goes with Advanced mode
    });
    dialog.exec();
    if (dialog.resetProgramChosen()) {
        emit resetProgramRequested();
        return;
    }
    if (m_projects)
        m_projects->applyBackupLimits();
}

void MainWindow::showAbout()
{
    QMessageBox box(QMessageBox::NoIcon, core::L(QStringLiteral("menu.aboutGitease")),
                    core::L(QStringLiteral("menu.hGiteaseVersionHPKeep"), {{QStringLiteral("version"), QApplication::applicationVersion()}, {QStringLiteral("version2"), QString::fromLatin1(qVersion())}}),
                    QMessageBox::Close, this);
    box.setIconPixmap(windowIcon().pixmap(64, 64));
    QPushButton *licences = box.addButton(core::L(QStringLiteral("menu.licencesMore")), QMessageBox::ActionRole);
    box.exec();
    if (box.clickedButton() != licences)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(core::L(QStringLiteral("menu.licencesTitle")));
    auto *text = new QTextBrowser(&dialog);
    text->setOpenExternalLinks(true);
    QFile file(core::ResourcePaths::file(QStringLiteral("licenses/LICENSES.md")));
    text->setMarkdown(file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : core::L(QStringLiteral("menu.licencesMissing")));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    dialog.resize(760, 600);
    dialog.exec();
}

QString MainWindow::onlineLoginFor(core::IGitBackend &backend) const
{
    // The account on the host the project is online at; GitHub's for SSH addresses and new projects.
    const HostSession *session = backend.state()->isOpen() ? m_connections.forRemote(backend.state()->status().remoteUrl) : nullptr;
    const HostSession &account = session ? *session : m_connections.gitHub();
    return account.isSignedIn() ? account.user().login : QString();
}

} // namespace gitease::ui
