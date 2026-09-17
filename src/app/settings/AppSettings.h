#pragma once

class QSettings;
class QString;

namespace gitease::app {

enum class ThemeMode {
    System,
    Light,
    Dark,
};

// Typed access to user preferences. Production code passes QSettings("GitEase", "GitEase").
class AppSettings {
public:
    explicit AppSettings(QSettings &settings);

    ThemeMode themeMode() const; // defaults to Dark
    void setThemeMode(ThemeMode mode);

    // The signed-in GitHub account (the token itself is in the OS keychain, never here).
    QString gitHubLogin() const;
    void setGitHubLogin(const QString &login);

    // Where downloaded projects go by default; empty = Documents/GitEase.
    QString projectsFolder() const;
    void setProjectsFolder(const QString &folder);

private:
    QSettings &m_settings;
};

} // namespace gitease::app
