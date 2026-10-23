#pragma once

#include <QList>
#include <QObject>
#include <QPoint>

#include <functional>

namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
class RecentReposStore;
}
namespace gitease::core {
class IGitBackend;
struct GitInstallation;
}

namespace gitease::ui {

class Connections;
class MainWindow;
class ThemeController;

/// Every GitEase window. There is one to start with; the only way to get another is to drag a
/// project tab out of a window's strip, and a window left with no tabs by a drag closes (docs/07).
/// Which windows were open, with which tabs, comes back on the next launch.
class WindowManager final : public QObject {
    Q_OBJECT
public:
    using BackendFactory = std::function<core::IGitBackend *(QObject *parent)>;

    WindowManager(const platform::IPlatform &platform, app::AppSettings &settings, app::RecentReposStore &recentRepos,
                  ThemeController &theme, Connections &connections, QObject *parent = nullptr);
    ~WindowManager() override;

    /// Shows the first window, at the size and place it was left in, while git is being looked for.
    void start();
    void showSearchingForGit();
    void showGitMissing(const core::GitInstallation &installation);
    /// Git is ready: `scratch` does the work with no project open, `makeBackend` builds one per tab,
    /// and every window remembered from last time comes back with its tabs.
    void setBackend(core::IGitBackend *scratch, BackendFactory makeBackend);
    /// Opens a folder (from the command line) in the first window.
    void openFolder(const QString &folder);

signals:
    void checkForGitRequested();
    /// A window's Settings confirmed Reset GitEase…
    void resetProgramRequested();

private:
    MainWindow *createWindow();
    /// Moves tab `index` of `source` into a new window placed at `where`.
    void tearOff(MainWindow *source, int index, const QPoint &where);
    /// Takes a window out of the list and lets it go; the last window is never let go this way.
    void release(MainWindow *window);
    /// Writes every window and its tabs down for the next launch.
    void save();
    /// Brings back every window remembered for the active profile, with its tabs.
    void restoreWindows();
    /// The picker in `window` chose `id`: at start that profile opens; later another one replaces
    /// every window's projects with its own.
    void onProfileChosen(MainWindow *window, const QString &id);
    /// Closes every window (after asking about old snapshots), makes `id` the active profile and
    /// opens its windows and projects. One profile at a time for the whole app.
    void switchProfile(const QString &id);
    /// Quits after one question covering every window's projects that still show an old snapshot.
    void quit();

    const platform::IPlatform &m_platform;
    app::AppSettings &m_settings;
    app::RecentReposStore &m_recentRepos;
    ThemeController &m_theme;
    Connections &m_connections;
    core::IGitBackend *m_scratch = nullptr;
    BackendFactory m_makeBackend;
    QList<MainWindow *> m_windows;
    bool m_restoring = false; ///< windows are coming back; saving now would forget the ones not back yet
    bool m_pickingAtStart = false; ///< the start's "Who's working?" is up; nothing is restored until it's answered
};

} // namespace gitease::ui
