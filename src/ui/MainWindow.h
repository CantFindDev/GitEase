#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/FolderInspection.h"

#include <QMainWindow>

#include <functional>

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
class GitMissingPage;
class RepositoryPage;
class ThemeController;
class WelcomePage;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const platform::IPlatform &platform, app::AppSettings &settings,
               app::RecentReposStore &recentRepos, ThemeController &theme, QWidget *parent = nullptr);

    void showSearchingForGit();
    void showGitMissing(const core::GitInstallation &installation);

    // Called once git is available. The window does not take ownership.
    void setBackend(core::IGitBackend *backend);

signals:
    void checkForGitRequested();

private:
    void createMenus();
    void updateActions();
    void updateRecentMenu();

    void chooseFolder();
    void inspectAndOpen(const QString &folder);
    void handleInspection(const core::FolderInspection &inspection);
    void offerToStartTracking(const QString &folder);
    void openRepository(const QString &root);
    void closeProject();
    void refreshStatus(bool userRequested);

    void showSettings();
    void showAbout();

    // Runs onSuccess when the operation succeeds; shows a friendly error dialog otherwise.
    void whenSucceeded(core::GitOperation *operation, std::function<void()> onSuccess);

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    app::RecentReposStore &m_recentRepos;
    ThemeController &m_theme;
    core::IGitBackend *m_backend = nullptr;

    QStackedWidget *m_pages;
    GitMissingPage *m_gitMissingPage;
    WelcomePage *m_welcomePage;
    RepositoryPage *m_repositoryPage = nullptr;
    AppStatusBar *m_statusBar;

    QAction *m_openAction = nullptr;
    QAction *m_closeAction = nullptr;
    QAction *m_refreshAction = nullptr;
    QMenu *m_recentMenu = nullptr;
};

} // namespace gitease::ui
