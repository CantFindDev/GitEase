#pragma once

#include "core/errors/UserFacingError.h"
#include "app/settings/AppSettings.h"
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
class RecentReposStore;
}
namespace gitease::core {
class GitOperation;
class IGitBackend;
struct GitInstallation;
}

namespace gitease::ui {

class AppStatusBar;
class Connections;
class HostSession;
class GitMissingPage;
class RepositoryTabs;
class ThemeController;
class OnboardingPage;
class WelcomePage;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const platform::IPlatform &platform, app::AppSettings &settings,
               app::RecentReposStore &recentRepos, ThemeController &theme, Connections &connections,
               QWidget *parent = nullptr);

    void showSearchingForGit();
    void showGitMissing(const core::GitInstallation &installation);

    // Called once git is available. `scratch` is the backend used before any project is open --
    // inspecting a folder, downloading one -- and `makeBackend` builds one per project tab. The
    // window does not own the scratch backend.
    void setBackend(core::IGitBackend *scratch, std::function<core::IGitBackend *(QObject *)> makeBackend);

    // Opens a project folder with the usual checks (not a project yet, part of a bigger one, ...).
    void openFolder(const QString &folder) { inspectAndOpen(folder); }

    /// Opens the projects a window had last time, in their order, with `active` in front.
    void restoreProjects(const QStringList &roots, int active);
    /// This window's tabs, the one in front and where the window is, for the next launch.
    app::WindowState windowState() const;
    /// The project tabs, once git is available; null before.
    RepositoryTabs *projects() const { return m_projects; }
    /// The next close goes ahead without asking about old snapshots: the question was already answered.
    void allowLeaving() { m_leaveConfirmed = true; }
    /// Shows "Who's working?"; `canGoBack` offers Back to what was there (not at start).
    void showProfilePicker(bool canGoBack);
    /// Leaves the picker for the projects, the Projects screen or the introduction.
    void leaveProfilePicker();

    /// Help → Start the tutorial…: makes the practice project (or offers the one there is) and opens
    /// it; the tutorial starts once it is open (docs/07, Tutorial).
    void startTutorial();

signals:
    void checkForGitRequested();
    /// A tab was dragged away from every window: it wants a window of its own at `globalPosition`.
    void tearOffRequested(gitease::ui::MainWindow *source, int index, const QPoint &globalPosition);
    /// The last tab was dragged into another window, leaving this one with nothing.
    void emptied(gitease::ui::MainWindow *window);
    /// Which projects this window holds, or their order, changed.
    void openProjectsChanged();
    /// The window is closing.
    void closing(gitease::ui::MainWindow *window);
    /// Quit was chosen: every window is asked about at once before GitEase quits.
    void quitRequested();
    /// A profile was chosen in the picker.
    void profileChosen(const QString &id);

protected:
    void closeEvent(QCloseEvent *event) override;
    /// Draws a one-pixel edge around a window with GitEase's own title bar, which has no system frame.
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    /// The login `backend`'s project is reserved under: the account on the host it is online at.
    QString onlineLoginFor(core::IGitBackend &backend) const;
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
    // Follows whichever project is in front: the status bar, the window title and the menus.
    void followCurrentProject(core::IGitBackend *backend);
    void rememberOpenProjects();
    // Ctrl+Tab and Ctrl+Shift+Tab: the next or previous open project, wrapping round.
    void stepThroughProjects(int step);
    void refreshStatus(bool userRequested);

    // Builds the repository screen again, which is how a change of wording reaches every sentence.
    void rebuildRepositoryPage();

    void showSettings();
    void showAbout();
    /// Shows the introduction from its first step.
    void showOnboarding();
    /// Leaves the introduction for the projects, or the Projects screen when none is open.
    void finishOnboarding();
    /// Opens the practice project at `folder`, or brings its tab to the front, and starts the tutorial in it.
    void openTutorialProject(const QString &folder);
    /// Starts the tutorial on the project in front, which must be the practice project at `root`.
    void beginTour(const QString &root);

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    app::RecentReposStore &m_recentRepos;
    ThemeController &m_theme;
    Connections &m_connections;
    HostSession &m_session; ///< the GitHub connection
    core::IGitBackend *m_backend = nullptr; // for work with no project open yet
    std::function<core::IGitBackend *(QObject *)> m_makeBackend;

    QStackedWidget *m_pages;
    GitMissingPage *m_gitMissingPage;
    WelcomePage *m_welcomePage;
    OnboardingPage *m_onboarding; ///< the introduction, on the first start and from Help
    class ProfilePickerPage *m_picker; ///< "Who's working?", at start and from Switch profile…
    bool m_picking = false;           ///< the picker is up; git becoming ready doesn't replace it
    RepositoryTabs *m_projects = nullptr;
    // What the window listens to on behalf of whichever project is in front.
    QList<QMetaObject::Connection> m_currentProject;
    AppStatusBar *m_statusBar;

    QAction *m_openAction = nullptr;
    QAction *m_downloadAction = nullptr;
    QAction *m_closeAction = nullptr;
    QAction *m_projectSettingsAction = nullptr; ///< File (macOS: application menu) → Project settings…
    QMenu *m_actionsMenu = nullptr;
    QAction *m_refreshAction = nullptr;
    QMenu *m_recentMenu = nullptr;
    QMenu *m_layoutMenu = nullptr;
    QAction *m_nextProjectAction = nullptr;
    QAction *m_previousProjectAction = nullptr;
    bool m_leaveConfirmed = false; ///< the old-snapshot question was answered for the close under way
    class TourController *m_tour = nullptr; ///< the tutorial, while it runs
    QString m_tutorialRoot;                 ///< the practice project the tutorial runs in, or is opening
};

} // namespace gitease::ui
