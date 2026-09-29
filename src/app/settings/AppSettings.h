#pragma once

#include <QByteArray>
#include <QStringList>

class QSettings;
class QString;

namespace gitease::app {

// Whether animations play: as the computer says, always, or never.
enum class AnimationMode { System, Always, Never };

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

    // Which panel layout the person chose, and where they dragged the panels afterwards
    // (docs/07). The state is Qt's own QMainWindow::saveState() blob.
    int panelLayoutPreset() const;
    QByteArray panelLayoutState() const;
    void setPanelLayout(int preset, const QByteArray &state);

    // How the Studio frame is split between the rail and the workspace (docs/ui/03 §3). One shape
    // for every project, so every tab looks the same.
    QByteArray studioSplitter() const;
    // Whether the Timeline rail shows put-aside work; on unless the person turned it off, because
    // nothing kept for them should be out of sight by default (docs/ui/04 §9).
    bool railShowsPutAside() const;
    // Whether the composer's main button saves and then syncs; "Save" alone unless chosen (Q-UI-4).
    bool saveAndSync() const;
    void setSaveAndSync(bool on);
    void setRailShowsPutAside(bool show);
    void setStudioSplitter(const QByteArray &state);

    // The projects that were open in tabs, in the order their tabs were in, and which one was in
    // front. Restored on the next launch (docs/07).
    QStringList openProjects() const;
    void setOpenProjects(const QStringList &roots);
    int activeProject() const;
    void setActiveProject(int index);

    // Advanced mode (docs/01): shows what GitEase is doing underneath -- the Git console, short
    // snapshot ids, the exact commands. It changes what you can SEE.
    bool advancedMode() const;
    void setAdvancedMode(bool advanced);

    // The separate switch that changes what you can DO: the destructive actions Simple mode does
    // not have at all. Off by default, per user, never turned on by an update (docs/01).
    bool destructiveActionsEnabled() const;
    void setDestructiveActionsEnabled(bool enabled);

    // "Original Git words" instead of GitEase's own: a wording overlay, not a second interface
    // (docs/09). Only offered while Advanced mode is on.
    bool gitWording() const;
    void setGitWording(bool gitWords);

    // Whether GitEase plays its own animations: as the operating system says (the default, so a
    // "reduce motion" setting is respected), always, or never. "Always" exists because Windows'
    // "Show animations" is often switched off for speed rather than for comfort, and then
    // following it would leave GitEase with no movement at all.
    AnimationMode animationMode() const;
    void setAnimationMode(AnimationMode mode);

    // Whether a file of this kind ("md") is shown rendered rather than as its source. Remembered
    // per file type, because the answer is about the kind of file and not about one file.
    bool showsRendered(const QString &fileType, bool byDefault) const;
    void setShowsRendered(const QString &fileType, bool rendered);

private:
    QSettings &m_settings;
};

} // namespace gitease::app
