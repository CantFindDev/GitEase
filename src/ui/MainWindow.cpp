#include "ui/shell/WindowFrame.h"
#include "ui/theme/Theme.h"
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
#include "ui/online/GitHubSession.h"
#include "ui/pages/RepositoryTabs.h"
#include "ui/pages/WelcomePage.h"
#include "ui/components/RegionSplit.h"
#include "ui/widgets/AppStatusBar.h"

#include <QApplication>
#include <QCloseEvent>
#include <QQuickWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QActionGroup>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTabBar>
#include <QPainter>
#include <QStandardPaths>

namespace gitease::ui {

MainWindow::MainWindow(const platform::IPlatform &platform, app::AppSettings &settings,
                       app::RecentReposStore &recentRepos, ThemeController &theme, GitHubSession &session,
                       QWidget *parent)
    : QMainWindow(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_recentRepos(recentRepos)
    , m_theme(theme)
    , m_session(session)
    , m_pages(new QStackedWidget(this))
    , m_gitMissingPage(new GitMissingPage(m_pages))
    , m_welcomePage(new WelcomePage(session, m_pages))
    , m_statusBar(new AppStatusBar(this))
{
    setWindowTitle(QStringLiteral("GitEase"));
    resize(960, 640);

    m_pages->addWidget(m_gitMissingPage);
    m_pages->addWidget(m_welcomePage);
    setCentralWidget(m_pages);
    setStatusBar(m_statusBar);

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
    // Zoomed, the window has no edge to draw or grab.
    if (event->type() == QEvent::WindowStateChange && windowFlags().testFlag(Qt::FramelessWindowHint)) {
        const int edge = isMaximized() || isFullScreen() ? 0 : 1;
        setContentsMargins(edge, edge, edge, edge);
    }
}

void MainWindow::createMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(core::L(QStringLiteral("menu.fileMenu")));

    m_openAction = fileMenu->addAction(core::L(QStringLiteral("menu.openProjectFolderMoreMenu")), QKeySequence::Open, this,
                                       &MainWindow::chooseFolder);
    m_downloadAction = fileMenu->addAction(core::L(QStringLiteral("menu.downloadProjectMoreMenu")), this, &MainWindow::downloadProject);
    m_recentMenu = fileMenu->addMenu(core::L(QStringLiteral("menu.openRecentMenu")));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::updateRecentMenu);
    m_closeAction = fileMenu->addAction(core::L(QStringLiteral("menu.closeProjectMenu")), QKeySequence::Close, this,
                                        &MainWindow::closeProject);
    fileMenu->addSeparator();

    // On macOS, these roles move the actions into the application menu automatically.
    QAction *settingsAction = fileMenu->addAction(core::L(QStringLiteral("menu.settingsMoreMenu")), QKeySequence::Preferences, this,
                                                  &MainWindow::showSettings);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    fileMenu->addSeparator();
    QAction *quitAction = fileMenu->addAction(core::L(QStringLiteral("menu.quitMenu")), QKeySequence::Quit, this, &MainWindow::quitRequested);
    quitAction->setMenuRole(QAction::QuitRole);

    QMenu *viewMenu = menuBar()->addMenu(core::L(QStringLiteral("menu.viewMenu")));
    m_refreshAction = viewMenu->addAction(core::L(QStringLiteral("menu.refreshMenu")), QKeySequence::Refresh, this,
                                          [this] { refreshStatus(true); });
    // The layout only ever moves what a screen already has (docs/07, strict layout): these put the
    // Content Viewer on one side of every screen that has one, or put everything back.
    m_layoutMenu = viewMenu->addMenu(core::L(QStringLiteral("menu.layoutMenu")));
    const auto placeViewers = [this](const QString &label, core::RegionSlot slot) {
        m_layoutMenu->addAction(label, this, [slot] { emit RegionLayouts::instance().placeAll(slot); });
    };
    placeViewers(core::L(QStringLiteral("menu.viewerRightMenu")), core::RegionSlot::Right);
    placeViewers(core::L(QStringLiteral("menu.viewerBottomMenu")), core::RegionSlot::Bottom);
    placeViewers(core::L(QStringLiteral("menu.viewerLeftMenu")), core::RegionSlot::Left);
    m_layoutMenu->addSeparator();
    m_layoutMenu->addAction(core::L(QStringLiteral("menu.resetLayoutMenu")), this, [this] {
        m_settings.forgetRegionArrangements();
        emit RegionLayouts::instance().resetAll();
    });

    viewMenu->addSeparator();
    // Moving between open projects without reaching for the mouse.
    m_nextProjectAction = viewMenu->addAction(core::L(QStringLiteral("menu.nextProjectMenu")),
                                              QKeySequence(Qt::CTRL | Qt::Key_Tab), this,
                                              [this] { stepThroughProjects(1); });
    m_previousProjectAction = viewMenu->addAction(core::L(QStringLiteral("menu.previousProjectMenu")),
                                                  QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), this,
                                                  [this] { stepThroughProjects(-1); });

    QMenu *helpMenu = menuBar()->addMenu(core::L(QStringLiteral("menu.helpMenu")));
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
        m_recentRepos.add(root);
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        m_pages->setCurrentWidget(m_projects);
        updateActions();
    });
    connect(m_projects, &RepositoryTabs::emptied, this, [this] { emit emptied(this); });
    connect(m_projects, &RepositoryTabs::tearOffRequested, this, [this](int index, const QPoint &where) {
        emit tearOffRequested(this, index, where);
    });
    connect(m_projects, &RepositoryTabs::lastTabClosed, this, [this] {
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        m_pages->setCurrentWidget(m_welcomePage);
        updateActions();
    });

    // So GitEase can tell the user's own reservations from other people's.
    connect(&m_session, &GitHubSession::changed, this, [this] {
        const QString login = m_session.isSignedIn() ? m_session.user().login : QString();
        m_backend->setOnlineAccount(login);
        if (core::IGitBackend *current = m_projects->currentBackend())
            current->setOnlineAccount(login);
    });
    m_backend->setOnlineAccount(m_session.isSignedIn() ? m_session.user().login : QString());

    // Every sentence in the repository screens is read once, when they are built. Changing the
    // wording set therefore means building them again, which is cheap and happens almost never.
    connect(&core::Localization::instance(), &core::Localization::changed, this,
            &MainWindow::rebuildRepositoryPage);

    m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    m_pages->setCurrentWidget(m_welcomePage);
    updateActions();
}

void MainWindow::restoreProjects(const QStringList &roots, int active)
{
    if (m_projects)
        m_projects->restore(roots, active);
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
                                    [this, state] { m_statusBar->showRepositoryStatus(state->status()); }));
    m_currentProject.append(connect(state, &core::RepositoryState::locksChanged, this,
                                    [this, state] { m_statusBar->showLocks(state->locks()); }));

    core::OperationQueue *queue = backend->queue();
    m_currentProject.append(connect(queue, &core::OperationQueue::operationStarted, this,
                                    [this](core::GitOperation *operation) {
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

    backend->setOnlineAccount(m_session.isSignedIn() ? m_session.user().login : QString());
    if (state->hasStatus())
        m_statusBar->showRepositoryStatus(state->status());
    m_statusBar->showLocks(state->locks());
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
    CloneDialog dialog(*m_backend, m_session, m_settings, this);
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
        m_theme.apply(mode);
    });
    connect(&dialog, &SettingsDialog::animationModeChanged, this, [this](app::AnimationMode mode) {
        m_settings.setAnimationMode(mode);
        Motion::setEnabled(mode == app::AnimationMode::Always
                           || (mode == app::AnimationMode::System && !m_platform.prefersReducedMotion()));
    });
    connect(&dialog, &SettingsDialog::wordingChanged, this, [this] {
        // Reloading the wording makes every screen re-read its sentences, because they all listen
        // for it (that is what the hot reload in debug builds already does).
        const QString language = qEnvironmentVariable("GITEASE_LANGUAGE", QStringLiteral("en"));
        core::Localization::instance().load(language, m_settings.gitWording());
    });
    connect(&dialog, &SettingsDialog::advancedModeChanged, this, [this](bool advanced) {
        if (m_projects)
            m_projects->setAdvancedMode(advanced);
    });
    dialog.exec();
}

void MainWindow::showAbout()
{
    QMessageBox::about(
        this, core::L(QStringLiteral("menu.aboutGitease")),
        core::L(QStringLiteral("menu.hGiteaseVersionHPKeep"), {{QStringLiteral("version"), QApplication::applicationVersion()}, {QStringLiteral("version2"), QString::fromLatin1(qVersion())}}));
}

} // namespace gitease::ui
