#pragma once

#include "app/settings/AppSettings.h"
#include "app/settings/RecentReposStore.h"

#include <QObject>
#include <QSettings>

#include <memory>

namespace gitease::platform {
class IPlatform;
}
namespace gitease::core {
class GitLocator;
class GitService;
struct GitInstallation;
}
namespace gitease::ui {
class MainWindow;
class ThemeController;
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

    QString m_folderToOpen;
    std::unique_ptr<platform::IPlatform> m_platform;
    QSettings m_qsettings;
    AppSettings m_settings;
    RecentReposStore m_recentRepos;
    ui::ThemeController *m_theme;
    core::GitLocator *m_locator;
    core::GitService *m_gitService = nullptr;
    std::unique_ptr<ui::MainWindow> m_window;
};

} // namespace gitease::app
