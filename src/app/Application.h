#pragma once

#include "app/settings/AppSettings.h"
#include "app/settings/ProfileStore.h"
#include "app/settings/RecentReposStore.h"

#include <QObject>
#include <QSettings>

#include <memory>

namespace gitease::platform {
class IPlatform;
}
namespace gitease::core {
class IHttpClient;
class GitLocator;
class GitService;
struct GitInstallation;
}
namespace gitease::ui {
class Connections;
class ThemeController;
class WindowManager;
}

namespace gitease::app {

// Wires the pieces together: platform, settings, theme, git discovery and the main window.
class Application final : public QObject {
    Q_OBJECT
public:
    Application();
    ~Application() override;

    // `folderToOpen` (e.g. from the command line) is opened once Git has been found.
    void start(const QString &folderToOpen = {});

private:
    void onGitLocated(const core::GitInstallation &installation);
    /// Forgets everything GitEase keeps on this computer (settings, profiles, sign-ins, its own data and
    /// caches, the practice project) and starts GitEase again as the first time. Projects are not touched.
    void resetProgram();

    QString m_folderToOpen;
    std::unique_ptr<platform::IPlatform> m_platform;
    QSettings m_qsettings;
    AppSettings m_settings;
    RecentReposStore m_recentRepos;
    ProfileStore m_profiles; ///< work, school, ...: whose projects, name and accounts are in use
    std::unique_ptr<core::IHttpClient> m_http;
    ui::Connections *m_connections; ///< GitHub and the GitLabs the active profile is connected to
    ui::ThemeController *m_theme;
    core::GitLocator *m_locator;
    core::GitService *m_gitService = nullptr;
    std::unique_ptr<ui::WindowManager> m_windows;
};

} // namespace gitease::app
