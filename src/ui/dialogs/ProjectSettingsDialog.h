#pragma once

#include "core/launch/ProjectEditors.h"
#include "core/lfs/BigFileStore.h"
#include "core/lfs/IgnoreList.h"
#include "core/local/ProjectConfig.h"

#include "core/model/Servers.h"

#include <QDialog>
#include <QHash>
#include <QList>

#include <functional>
#include <optional>

class QFont;
class QLabel;
class QLineEdit;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace gitease::core {
class GitOperation;
class IGitBackend;
}

namespace gitease::ui {

class PillButton;
class RailNav;
class SettingsCard;
class Switch;

/// One project's own settings (the ⋯ menu's "Project settings…"): what it leaves out, which kinds of
/// file it stores alongside itself, and its tags and conventions. Every project has
/// its own; the app-wide ones stay in Settings. Laid out like Settings (docs/07 "Depth").
class ProjectSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    /// What the pages other than "Files left out" open; the project page owns those dialogs.
    struct Actions {
        std::function<void()> bigFiles; ///< "Big files (photos, video, 3D)…"
        std::function<void(bool conventions)> tagLists; ///< edit the project's conventions, or its tags
        int bigFileKeepDays = core::BigFileStore::kDefaultKeepDays; ///< Settings: days of snapshots that keep their big files
    };

    /// The pages another part of GitEase opens the window on.
    enum class Page {
        First,   ///< the first page, Name and icon
        Servers, ///< the switcher's "Servers…"
        Editor,  ///< the Open in button's "Which file opens…"
    };

    ProjectSettingsDialog(core::IGitBackend &backend, bool advanced, Actions actions, QWidget *parent = nullptr);

    /// Opens on the Servers page (the switcher's "Servers…").
    void showServersPage();
    /// Opens on `page`.
    void showPage(Page page);

private:
    /// The Name and icon page: the project's name, colour and icon, shared with the team.
    void buildLookPage();
    /// A page with a heading, a line of explanation and a nav card; returns where its content goes.
    QVBoxLayout *addPage(const QString &title, const QString &intro, const QString &iconName);
    /// Reads the project's lists and what they leave out right now, and fills the rule list.
    void reloadRules();
    /// Lays out the rule list from the top list's text and what each rule leaves out.
    void showRules(const QByteArray &topList, const QList<core::LeftOutMatch> &matches);
    /// Runs one change to the lists, then reads them again; errors are shown on the way.
    void runListChange(core::GitOperation *operation);
    /// Reads which kinds of file the project stores alongside itself and lists its own ones.
    void reloadKinds();
    /// Lays out the project's own kinds of big file from every pattern it stores alongside.
    void showKinds(const QStringList &tracked);
    /// Runs one change to the kinds stored alongside, then reads them again; errors are shown on the way.
    void runKindChange(core::GitOperation *operation);
    /// Advanced mode: the whole top .gitignore as text, saved as its own snapshot.
    void editAsText();
    /// Advanced mode: the whole top .gitattributes as text, saved as its own snapshot.
    void editKindsAsText();
    /// A card with the one row "Edit the file as text" for `fileName`, whose button runs `edit`.
    QWidget *makeAsTextCard(const QString &fileName, const QString &hint, const std::function<void()> &edit);
    /// Shows `contents` of `fileName` to edit under `intro`; what to save, or nothing when the person gave up.
    std::optional<QByteArray> askFileText(const QString &fileName, const QString &intro, const QByteArray &contents);
    /// The Open in page: which file the tab strip's button opens (shared) and with which program (this computer).
    void buildEditorPage();
    /// Looks through the project for what a program opens, then lays out the Open in page.
    void reloadEditor();
    /// One row per file found, the chosen one marked; then the program for it.
    void showEditor(const QList<core::ProjectEditors::Entry> &entries, const std::optional<QString> &chosen);
    /// Reads the project's servers and lays out their rows.
    void reloadServers();
    /// One row per server: Use this one, Rename…, Remove.
    void showServers(const QList<core::ServerInfo> &servers);
    /// "Add a server…": a new project on a connected account, or an address; then offers to use it.
    void addServer();

    /// The Big files page's "Reserving automatically" card (docs/17 TA-3), shared with the team.
    void buildAutoReserveCard(QVBoxLayout *page, const QFont &headingFont);
    /// Saves the card's choices when they differ from what was saved.
    void saveAutoReserve();
    /// The Servers page's "Changes in other versions" card (docs/17 TA-5), shared with the team.
    void buildOtherVersionsCard(QVBoxLayout *page, const QFont &headingFont);
    /// Saves the card's choices when they differ from what was saved.
    void saveOtherVersions();

    /// Measures the big-file store and shows it in the Space row.
    void reloadSpace();
    /// "Free up space…": asks, then clears the older big files.
    void freeUpSpace();

    core::IGitBackend &m_backend;
    Actions m_actions;
    QLabel *m_space = nullptr;        ///< "4.2 GB here · 1.3 GB can go"
    PillButton *m_freeSpace = nullptr;
    core::BigFileSpace m_lastSpace;
    Switch *m_autoReserveOn = nullptr;
    Switch *m_autoReserveText = nullptr;
    QLineEdit *m_autoReserveVersions = nullptr;
    QLineEdit *m_autoReserveFolders = nullptr;
    core::ProjectConfig::AutoReserve m_savedAutoReserve;
    Switch *m_otherVersionsOn = nullptr;
    QSpinBox *m_otherVersionsDays = nullptr;
    QLineEdit *m_otherVersionsSkipped = nullptr;
    core::ProjectConfig::OtherVersions m_savedOtherVersions;
    int m_spaceReload = 0;
    RailNav *m_nav;
    QStackedWidget *m_pages;
    QLineEdit *m_newRule = nullptr;
    PillButton *m_addRule = nullptr;
    SettingsCard *m_rules = nullptr;
    QVBoxLayout *m_rulesLayout = nullptr;
    QLineEdit *m_newKind = nullptr;
    PillButton *m_addKind = nullptr;
    QLabel *m_presetKinds = nullptr; ///< which of the usual kinds are on, under the Choose… row
    SettingsCard *m_kinds = nullptr;
    QVBoxLayout *m_kindsLayout = nullptr;
    int m_kindsReload = 0;
    SettingsCard *m_servers = nullptr;
    QVBoxLayout *m_serversLayout = nullptr;
    int m_serversPage = 0;
    int m_editorPage = 0;
    SettingsCard *m_editorFiles = nullptr;
    QVBoxLayout *m_editorFilesLayout = nullptr;
    SettingsCard *m_editorProgram = nullptr;
    QVBoxLayout *m_editorProgramLayout = nullptr;
    int m_editorReload = 0; ///< the newest search; older answers are dropped
    int m_reload = 0; ///< the newest reloadRules question; older answers are dropped
};

} // namespace gitease::ui
