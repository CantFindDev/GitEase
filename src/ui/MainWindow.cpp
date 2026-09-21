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
#include "ui/dialogs/IconGalleryDialog.h"
#include "ui/dialogs/SettingsDialog.h"
#include "ui/pages/GitMissingPage.h"
#include "ui/online/GitHubSession.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/pages/WelcomePage.h"
#include "ui/widgets/AppStatusBar.h"

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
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
    showSearchingForGit();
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
    QAction *quitAction = fileMenu->addAction(core::L(QStringLiteral("menu.quitMenu")), QKeySequence::Quit, qApp, &QApplication::quit);
    quitAction->setMenuRole(QAction::QuitRole);

    QMenu *viewMenu = menuBar()->addMenu(core::L(QStringLiteral("menu.viewMenu")));
    m_refreshAction = viewMenu->addAction(core::L(QStringLiteral("menu.refreshMenu")), QKeySequence::Refresh, this,
                                          [this] { refreshStatus(true); });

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
#ifndef NDEBUG
    // Debug builds only: every icon the registry knows, with its name, so one can be picked by
    // looking rather than by guessing (docs/09).
    helpMenu->addAction(core::L(QStringLiteral("menu.showIconsMenu")), this, [this] {
        IconGalleryDialog(this).exec();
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
    const bool repoOpen = haveGit && m_backend->state()->isOpen();
    m_openAction->setEnabled(haveGit);
    m_downloadAction->setEnabled(haveGit);
    m_recentMenu->setEnabled(haveGit);
    m_closeAction->setEnabled(repoOpen);
    m_refreshAction->setEnabled(repoOpen);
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

void MainWindow::setBackend(core::IGitBackend *backend)
{
    Q_ASSERT(!m_backend);
    m_backend = backend;

    m_repositoryPage = new RepositoryPage(*backend, m_platform, m_session, m_settings, m_pages);
    m_pages->addWidget(m_repositoryPage);

    core::RepositoryState *state = backend->state();
    connect(state, &core::RepositoryState::statusChanged, this,
            [this, state] { m_statusBar->showRepositoryStatus(state->status()); });
    connect(state, &core::RepositoryState::locksChanged, this,
            [this, state] { m_statusBar->showLocks(state->locks()); });

    // So GitEase can tell the user's own reservations from other people's.
    const auto tellBackendWhoIsSignedIn = [this, backend] {
        backend->setOnlineAccount(m_session.isSignedIn() ? m_session.user().login : QString());
    };
    connect(&m_session, &GitHubSession::changed, this, tellBackendWhoIsSignedIn);
    tellBackendWhoIsSignedIn();

    core::OperationQueue *queue = backend->queue();
    connect(queue, &core::OperationQueue::operationStarted, this,
            [this](core::GitOperation *operation) { m_statusBar->setBusy(true, operation->description()); });
    connect(queue, &core::OperationQueue::busyChanged, this, [this](bool busy) {
        if (!busy)
            m_statusBar->setBusy(false);
    });

    m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    m_pages->setCurrentWidget(m_welcomePage);
    updateActions();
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
    ui::whenSucceeded(this, m_backend->openRepository(root), [this] {
        const QString openedRoot = m_backend->state()->root();
        m_recentRepos.add(openedRoot);
        m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
        setWindowTitle(core::L(QStringLiteral("menu.fileGitease"), {{QStringLiteral("file"), QFileInfo(openedRoot).fileName()}}));
        m_pages->setCurrentWidget(m_repositoryPage);
        updateActions();
    });
}

void MainWindow::closeProject()
{
    if (!m_backend)
        return;
    m_backend->closeRepository();
    m_statusBar->clearRepository();
    setWindowTitle(QStringLiteral("GitEase"));
    m_welcomePage->setRecentProjects(m_recentRepos.existingProjects());
    m_pages->setCurrentWidget(m_welcomePage);
    updateActions();
}

void MainWindow::refreshStatus(bool userRequested)
{
    if (!m_backend || !m_backend->state()->isOpen())
        return;
    core::GitOperation *operation = m_backend->refreshStatus();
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
    SettingsDialog dialog(m_settings.themeMode(), m_settings.reduceAnimations(), this);
    connect(&dialog, &SettingsDialog::themeModeChanged, this, [this](app::ThemeMode mode) {
        m_settings.setThemeMode(mode);
        m_theme.apply(mode);
    });
    connect(&dialog, &SettingsDialog::reduceAnimationsChanged, this, [this](bool reduce) {
        m_settings.setReduceAnimations(reduce);
        // The operating system's own setting still wins: this can only ask for less movement.
        Motion::setEnabled(!reduce && !m_platform.prefersReducedMotion());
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
