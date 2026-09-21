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

    // Whether GitEase plays its own animations. The operating system's own "reduce motion"
    // setting turns them off whatever this says; this is the switch for someone whose computer
    // has no such setting, or who wants GitEase quieter than the rest of it.
    bool reduceAnimations() const;
    void setReduceAnimations(bool reduce);

    // Whether a file of this kind ("md") is shown rendered rather than as its source. Remembered
    // per file type, because the answer is about the kind of file and not about one file.
    bool showsRendered(const QString &fileType, bool byDefault) const;
    void setShowsRendered(const QString &fileType, bool rendered);

private:
    QSettings &m_settings;
};

} // namespace gitease::app
