#pragma once

#include "core/lfs/IgnoreList.h"

#include <QDialog>
#include <QHash>
#include <QList>

#include <functional>

class QLineEdit;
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

/// One project's own settings (the ⋯ menu's "Project settings…"): what it leaves out, which kinds of
/// file it stores alongside itself, its tags and conventions, and your sound tag. Every project has
/// its own; the app-wide ones stay in Settings. Laid out like Settings (docs/07 "Depth").
class ProjectSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    /// What the pages other than "Files left out" open; the project page owns those dialogs.
    struct Actions {
        std::function<void()> bigFiles;       ///< "Big files (photos, video, 3D)…"
        std::function<void()> tagLists;       ///< "Tags and conventions…"
        std::function<void()> chooseSoundTag; ///< pick a sound file for your sound tag
        std::function<void()> removeSoundTag; ///< take your sound tag away
        std::function<bool()> hasSoundTag;    ///< whether you have one now
    };

    ProjectSettingsDialog(core::IGitBackend &backend, bool advanced, Actions actions, QWidget *parent = nullptr);

private:
    /// A page with a heading, a line of explanation and a nav card; returns where its content goes.
    QVBoxLayout *addPage(const QString &title, const QString &intro, const QString &iconName);
    /// Reads the project's lists and what they leave out right now, and fills the rule list.
    void reloadRules();
    /// Lays out the rule list from the top list's text and what each rule leaves out.
    void showRules(const QByteArray &topList, const QList<core::LeftOutMatch> &matches);
    /// Runs one change to the lists, then reads them again; errors are shown on the way.
    void runListChange(core::GitOperation *operation);
    /// Advanced mode: the whole top .gitignore as text, saved as its own snapshot.
    void editAsText();
    /// Shows or hides "Remove your sound tag" for whether you have one.
    void updateSoundTag();

    core::IGitBackend &m_backend;
    Actions m_actions;
    RailNav *m_nav;
    QStackedWidget *m_pages;
    QLineEdit *m_newRule = nullptr;
    PillButton *m_addRule = nullptr;
    SettingsCard *m_rules = nullptr;
    QVBoxLayout *m_rulesLayout = nullptr;
    PillButton *m_removeSoundTag = nullptr;
    int m_reload = 0; ///< the newest reloadRules question; older answers are dropped
};

} // namespace gitease::ui
