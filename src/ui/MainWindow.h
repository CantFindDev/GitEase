#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/FolderInspection.h"

#include <QMainWindow>

class QAction;
class QMenu;
class QStackedWidget;

namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
class RecentReposStore;
}
namespace gitease::core {
class GitOperation;
class IGitBackend;
struct GitInstallation;
}

namespace gitease::ui {

class AppStatusBar;
class GitHubSession;
class GitMissingPage;
class RepositoryPage;
class ThemeController;
class WelcomePage;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const platform::IPlatform &platform, app::AppSettings &settings,
               app::RecentReposStore &recentRepos, ThemeController &theme, GitHubSession &session,
               QWidget *parent = nullptr);

    void showSearchingForGit();
    void showGitMissing(const core::GitInstallation &installation);

    // Called once git is available. The window does not take ownership.
    void setBackend(core::IGitBackend *backend);

    // Opens a project folder with the usual checks (not a project yet, part of a bigger one, ...).
    void openFolder(const QString &folder) { inspectAndOpen(folder); }

signals:
    void checkForGitRequested();

private:
    void createMenus();
    void updateActions();
    void updateRecentMenu();

    void chooseFolder();
    void downloadProject();
    void inspectAndOpen(const QString &folder);
    void handleInspection(const core::FolderInspection &inspection);
    void offerToStartTracking(const QString &folder);
    void openRepository(const QString &root);
    void closeProject();
    void refreshStatus(bool userRequested);

    void showSettings();
    void showAbout();

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    app::RecentReposStore &m_recentRepos;
    ThemeController &m_theme;
    GitHubSession &m_session;
    core::IGitBackend *m_backend = nullptr;

    QStackedWidget *m_pages;
    GitMissingPage *m_gitMissingPage;
    WelcomePage *m_welcomePage;
    RepositoryPage *m_repositoryPage = nullptr;
    AppStatusBar *m_statusBar;

    QAction *m_openAction = nullptr;
    QAction *m_downloadAction = nullptr;
    QAction *m_closeAction = nullptr;
    QAction *m_refreshAction = nullptr;
    QMenu *m_recentMenu = nullptr;
};

} // namespace gitease::ui
