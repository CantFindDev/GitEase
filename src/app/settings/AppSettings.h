#pragma once

#include <QList>
#include <utility>

#include <QByteArray>
#include <QList>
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

/// One GitEase window as it is remembered for the next launch: its projects' tabs, in order, which
/// one was in front, and where the window was.
struct WindowState {
    QStringList roots;
    int active = 0;
    QByteArray geometry;
};

// Typed access to user preferences. Production code passes QSettings("GitEase", "GitEase").
class AppSettings {
public:
    explicit AppSettings(QSettings &settings);

    ThemeMode themeMode() const; // defaults to Dark
    void setThemeMode(ThemeMode mode);
    /// The theme added from a file that is in use (its id, ui/theme/ThemeFiles), or empty for the
    /// built-in one themeMode() names.
    QString customTheme() const;
    void setCustomTheme(const QString &id);

    // The signed-in GitHub account (the token itself is in the OS keychain, never here).
    QString gitHubLogin() const;
    void setGitHubLogin(const QString &login);
    /// The GitHub account the profile signed out of, offered again as "Sign in again"; empty after
    /// the connection was removed.
    QString gitHubLastLogin() const;
    void setGitHubLastLogin(const QString &login);
    /// The same two for the connection kept under `prefix` ("github", "gitlab/<host>").
    QString accountLogin(const QString &prefix) const;
    void setAccountLogin(const QString &prefix, const QString &login);
    QString accountLastLogin(const QString &prefix) const;
    void setAccountLastLogin(const QString &prefix, const QString &login);
    /// The servers of their own (GitLabs and plain Git servers) this profile is connected to, as
    /// core::Host::stored keeps them, in the order they were added.
    QStringList serverEntries() const;
    void setServerEntries(const QStringList &entries);

    /// Reads and writes the per-profile settings (recent projects, windows, GitHub account,
    /// picture) under `scope` ("profiles/<id>/", ProfileStore::scope); empty uses the old top-level keys.
    void setProfileScope(const QString &scope);

    // Where downloaded projects go by default; empty = Documents/GitEase.
    QString projectsFolder() const;
    void setProjectsFolder(const QString &folder);

    /// How one screen's regions are arranged ("changes", "history", ...), as written by
    /// core::writeArrangement. Empty until the person moves something.
    QString regionArrangement(const QString &screen) const;
    void setRegionArrangement(const QString &screen, const QString &arrangement);
    /// The Inspector's split between its viewer and its versions and details, as QSplitter::saveState
    /// wrote it; empty until the person moves the split. Shared by every screen.
    QByteArray inspectorSplit() const;
    void setInspectorSplit(const QByteArray &state);
    /// Puts every screen back to its default arrangement ("Reset the layout").
    void forgetRegionArrangements();
    /// Deletes what the old docking system saved (layout/preset, layout/state): it could describe
    /// floating or stacked panels, which no longer exist. Run once at startup.
    void forgetOldPanelLayout();

    // How the Studio frame is split between the rail and the workspace (docs/ui/03 §3). One shape
    // for every project, so every tab looks the same.
    QByteArray studioSplitter() const;
    // Whether the composer's main button saves and then syncs; "Save" alone unless chosen (Q-UI-4).
    bool saveAndSync() const;
    void setSaveAndSync(bool on);
    /// Whether lining versions up asks before it uploads them; on until this person chose "don't ask
    /// again". Kept on this computer only, never shared with the team.
    bool askBeforeLineUpUpload() const;
    void setAskBeforeLineUpUpload(bool ask);
    /// The description height the person dragged the composer to, in pixels; 0 follows the text.
    int composerDescriptionHeight() const;
    void setComposerDescriptionHeight(int height);
    /// Whether Changed files also lists what the project leaves out (the eye beside "Folders").
    bool showLeftOut() const;
    void setShowLeftOut(bool shown);
    /// How Changed files lists the files: as rows (false) or as picture tiles (true).
    bool filesAsPictures() const;
    void setFilesAsPictures(bool pictures);
    /// The picture tiles' side in logical pixels.
    int fileTileSide() const;
    void setFileTileSide(int side);
    /// How Changed files groups its rows, as a core::FileTreeModel::Grouping number.
    int fileGrouping() const;
    void setFileGrouping(int grouping);
    void setStudioSplitter(const QByteArray &state);
    /// Whether the rail (the timeline on the left) is hidden, in every window and project.
    bool railHidden() const;
    void setRailHidden(bool hidden);
    /// Whether the sections at the foot of the rail (Put aside, Help, Notes...) are folded away; open at first.
    bool railSectionsFolded() const;
    void setRailSectionsFolded(bool folded);
    /// Whether the rail sits on the right of the window instead of the left, in every project.
    bool railOnRight() const;
    void setRailOnRight(bool onRight);
    /// Whether every screen's Content Viewer is pinned beside its region; unpinned it floats over it.
    bool viewerPinned() const;
    void setViewerPinned(bool pinned);
    /// What shows behind pictures in the image viewer, by its ImageBackdrop name; empty until chosen.
    QString imageBackdrop() const;
    void setImageBackdrop(const QString &name);
    /// The central conventions and tags every project starts from, in .gitease/config.json's shape;
    /// empty until changed in Settings.
    QByteArray centralTagLists() const;
    void setCentralTagLists(const QByteArray &json);
    /// The width chosen for the snapshot details over "All versions"; 0 until one is chosen.
    int detailsPanelWidth() const;
    void setDetailsPanelWidth(int width);
    /// The share of a screen's width the unpinned Content Viewer takes, 0 to 1.
    double viewerFloatShare() const;
    void setViewerFloatShare(double share);
    /// Where this person's profile picture comes from: "github" (the default), "custom" or "none".
    QString pictureSource() const;
    void setPictureSource(const QString &source);

    /// Every window that was open, with its tabs, restored on the next launch (docs/07). A list
    /// saved before windows existed (tabs/open) reads as one window.
    QList<WindowState> openWindows() const;
    void setOpenWindows(const QList<WindowState> &windows);

    // Advanced mode (docs/01): shows what GitEase is doing underneath -- the Git console, short
    // snapshot ids, the exact commands. It changes what you can SEE.
    bool advancedMode() const;
    void setAdvancedMode(bool advanced);

    /// Whether actions that throw kept work away (forgetting backups or put-aside work, deleting an
    /// unmerged version) are offered: always, each behind a confirmation that says what is lost.
    bool destructiveActionsEnabled() const;

    /// Whether the Git console echoes the commands GitEase's own actions run (docs/01). Reads false
    /// while Advanced mode is off.
    bool echoCommands() const;
    void setEchoCommands(bool echo);

    /// The language of GitEase's words ("en", "tr"); by default the computer's own when GitEase has it.
    /// GITEASE_LANGUAGE, when set, still wins (for trying a language out).
    QString language() const;
    void setLanguage(const QString &language);

    /// The status this person chose ("online", "dnd", "invisible"; docs/08). Default online.
    QString presenceStatus() const;
    void setPresenceStatus(const QString &status);
    /// Whether a desktop notification says so when someone @mentions this person in a note. Default on.
    bool notifyMentions() const;
    void setNotifyMentions(bool on);
    /// Whether a desktop notification says so when teammates' new snapshots arrive online. Default off.
    bool notifyArrivals() const;
    void setNotifyArrivals(bool on);

    /// The people (note userIds) whose sound tags and notifications stay quiet.
    QStringList mutedPeople() const;
    void setMutedPeople(const QStringList &userIds);

    /// Whether teammates' producer tags play when their work arrives (docs/08). Off until chosen.
    bool producerTagsEnabled() const;
    void setProducerTagsEnabled(bool enabled);
    /// How loud producer tags play, 0..100 (default 70).
    int producerTagVolume() const;
    void setProducerTagVolume(int volume);

    /// Whether the introduction was finished or skipped once; until then it opens on start.
    bool onboardingDone() const;
    void setOnboardingDone(bool done);

    /// Puts every preference the Settings window shows back to how GitEase starts: appearance,
    /// animations, safety backup limits and everything under Advanced. Windows and projects stay.
    void resetPreferences();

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

    /// How many safety backups each project keeps (1 to 50, default 5) before the oldest are forgotten.
    int backupKeepCount() const;
    void setBackupKeepCount(int count);
    /// How much space one project's safety backups may take, in bytes; 0 means no limit. Default 2 GB.
    qint64 backupMaxBytes() const;
    void setBackupMaxBytes(qint64 bytes);

    /// Whether teammates' new big files are downloaded in the background before Sync (docs/17 TA-1). Default on.
    bool downloadAhead() const;
    void setDownloadAhead(bool on);
    /// Whether that also happens on a connection the computer calls metered. Default off.
    bool downloadAheadOnMetered() const;
    void setDownloadAheadOnMetered(bool on);
    /// The biggest single file downloaded ahead, in bytes; 0 means no limit. Default 2 GB.
    qint64 downloadAheadMaxFileBytes() const;
    void setDownloadAheadMaxFileBytes(qint64 bytes);
    /// Whether older big files are cleared from each project's store once a week (docs/17 TA-2). Default on.
    bool clearOldBigFiles() const;
    void setClearOldBigFiles(bool on);
    /// How many days of snapshots keep their big files when clearing (1 to 365, default 14).
    int bigFileKeepDays() const;
    void setBigFileKeepDays(int days);

    // Whether a file of this kind ("md") is shown rendered rather than as its source. Remembered
    // per file type, because the answer is about the kind of file and not about one file.
    bool showsRendered(const QString &fileType, bool byDefault) const;
    void setShowsRendered(const QString &fileType, bool rendered);

private:
    /// `key` inside the active profile's scope.
    QString scoped(const QString &key) const;

    QSettings &m_settings;
    QString m_scope;
};

} // namespace gitease::app
