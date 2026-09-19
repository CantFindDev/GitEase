#include "ui/MainWindow.h"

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
#include "ui/dialogs/CloneDialog.h"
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
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));

    m_openAction = fileMenu->addAction(tr("&Open Project Folder…"), QKeySequence::Open, this,
                                       &MainWindow::chooseFolder);
    m_downloadAction = fileMenu->addAction(tr("&Download a Project…"), this, &MainWindow::downloadProject);
    m_recentMenu = fileMenu->addMenu(tr("Open &Recent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::updateRecentMenu);
    m_closeAction = fileMenu->addAction(tr("&Close Project"), QKeySequence::Close, this,
                                        &MainWindow::closeProject);
    fileMenu->addSeparator();

    // On macOS, these roles move the actions into the application menu automatically.
    QAction *settingsAction = fileMenu->addAction(tr("&Settings…"), QKeySequence::Preferences, this,
                                                  &MainWindow::showSettings);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    fileMenu->addSeparator();
    QAction *quitAction = fileMenu->addAction(tr("&Quit"), QKeySequence::Quit, qApp, &QApplication::quit);
    quitAction->setMenuRole(QAction::QuitRole);

    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    m_refreshAction = viewMenu->addAction(tr("&Refresh"), QKeySequence::Refresh, this,
                                          [this] { refreshStatus(true); });

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    QAction *aboutAction = helpMenu->addAction(tr("&About GitEase"), this, &MainWindow::showAbout);
    aboutAction->setMenuRole(QAction::AboutRole);
    QAction *aboutQtAction = helpMenu->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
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
        m_recentMenu->addAction(tr("No recent projects"))->setEnabled(false);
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

    m_repositoryPage = new RepositoryPage(*backend, m_platform, m_session, m_pages);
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

    m_welcomePage->setRecentProjects(m_recentRepos.existingEntries());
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
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Choose a project folder"), start);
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
        QMessageBox box(QMessageBox::Question, tr("This folder is part of a bigger project"),
                        tr("\"%1\" is inside the project \"%2\". GitEase works with whole projects.")
                            .arg(shownFolder, core::PathUtils::displayPath(inspection.repositoryRoot)),
                        QMessageBox::Cancel, this);
        QPushButton *open = box.addButton(tr("Open the whole project"), QMessageBox::AcceptRole);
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
        QMessageBox::information(this, tr("GitEase can't open this folder"),
                                 tr("\"%1\" holds Git's internal data rather than your files. "
                                    "Choose the project folder itself.").arg(shownFolder));
        break;

    case Kind::Missing:
        m_recentRepos.remove(inspection.folder);
        m_welcomePage->setRecentProjects(m_recentRepos.existingEntries());
        QMessageBox::information(this, tr("Folder not found"),
                                 tr("\"%1\" doesn't exist anymore. It may have been moved, renamed or "
                                    "deleted.").arg(shownFolder));
        break;
    }
}

void MainWindow::offerToStartTracking(const QString &folder)
{
    const QFileInfo info(folder);
    const QFileInfo home(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    if (info.isRoot() || info == home) {
        QMessageBox::information(this, tr("This folder is too big to track"),
                                 tr("Choose a folder for one specific project inside it instead, for "
                                    "example one book, game or design."));
        return;
    }

    QMessageBox box(QMessageBox::Question, tr("Start tracking this folder?"),
                    tr("GitEase isn't keeping snapshots of \"%1\" yet.\n\nStart tracking it? Your files "
                       "stay exactly as they are.").arg(core::PathUtils::displayPath(folder)),
                    QMessageBox::Cancel, this);
    QPushButton *track = box.addButton(tr("Start tracking"), QMessageBox::AcceptRole);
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
        m_welcomePage->setRecentProjects(m_recentRepos.existingEntries());
        setWindowTitle(tr("%1 — GitEase").arg(QFileInfo(openedRoot).fileName()));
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
    m_welcomePage->setRecentProjects(m_recentRepos.existingEntries());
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
    SettingsDialog dialog(m_settings.themeMode(), this);
    connect(&dialog, &SettingsDialog::themeModeChanged, this, [this](app::ThemeMode mode) {
        m_settings.setThemeMode(mode);
        m_theme.apply(mode);
    });
    dialog.exec();
}

void MainWindow::showAbout()
{
    QMessageBox::about(
        this, tr("About GitEase"),
        tr("<h3>GitEase %1</h3>"
           "<p>Keep snapshots of your work and share it with your team.</p>"
           "<p>Built with Qt %2, used under the GNU Lesser General Public License v3. "
           "Qt is a trademark of The Qt Company. See \"About Qt\" for details.</p>")
            .arg(QApplication::applicationVersion(), QString::fromLatin1(qVersion())));
}

} // namespace gitease::ui
