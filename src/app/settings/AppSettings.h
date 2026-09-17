#pragma once

class QSettings;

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

private:
    QSettings &m_settings;
};

} // namespace gitease::app
