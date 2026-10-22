#pragma once

#include "core/launch/ProjectEditors.h"

#include <QPointer>
#include <QWidget>

#include <functional>
#include <optional>

class QTimer;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class SplitButton;

/// Opening a project's main file or folder in its program ("Open in…", docs/07), shared by the
/// tab strip's button and Project settings.
namespace EditorLaunch {

/// The words for the program of `entry`: "Unity 2022.3.10f1", "FL Studio", or the file's name when
/// no kind knows it.
QString programName(const core::ProjectEditors::Entry &entry);
/// "Open in Unity", or "Open Song.flp" for a file no kind knows.
QString buttonText(const core::ProjectEditors::Entry &entry);
/// The registry icon for `entry`.
QString iconName(const core::ProjectEditors::Entry &entry);
/// The program to start `entry` with on this computer: the one chosen by hand for the project, else
/// one found; empty for the computer's own program (or none, for Unity and Godot).
QString programFor(const core::ProjectEditors::Entry &entry, const QString &root, const QString &localFolder);
/// Whether `entry`'s program was chosen by hand for this project on this computer (and still exists).
bool isChosenByHand(const core::ProjectEditors::Entry &entry, const QString &localFolder);
/// Starts `entry`'s program. When the program is missing or fails to start it says so over `parent`
/// and offers to choose it (and Unity Hub when the exact Unity is not installed).
void open(QWidget *parent, const core::ProjectEditors::Entry &entry, const QString &root, const QString &localFolder);
/// Asks for the program that opens entries of `entry`'s kind and keeps it for this project on this
/// computer. Returns whether one was chosen.
bool chooseProgram(QWidget *parent, const core::ProjectEditors::Entry &entry, const QString &localFolder);
/// Forgets the program chosen by hand for `entry`'s kind in this project.
void forgetProgram(const core::ProjectEditors::Entry &entry, const QString &localFolder);

} // namespace EditorLaunch

/// The tab strip's "Open in Unity" button for the project in front (docs/07): opens its main file
/// or folder in its program; the arrow lists the other things found, choosing the program and which
/// file opens. Hidden while the project has nothing a program opens.
class EditorLauncherButton final : public QWidget {
    Q_OBJECT
public:
    explicit EditorLauncherButton(QWidget *parent = nullptr);

    /// Follows the project of `backend` (null: none, the button hides).
    void setBackend(core::IGitBackend *backend);
    /// What "Which file opens…" does: Project settings on its "Open in" page.
    void setOpenSettings(std::function<void()> openSettings) { m_openSettings = std::move(openSettings); }
    /// Looks through the project again, e.g. after its settings changed.
    void rescan();

private:
    /// Shows what the last search found.
    void showFound(const QList<core::ProjectEditors::Entry> &entries, const std::optional<QString> &chosen);
    /// Fills the arrow's menu from what was found.
    void fillMenu();

    SplitButton *m_button;
    QPointer<core::IGitBackend> m_backend;
    QTimer *m_later;  ///< puts a search off while the project keeps changing
    QString m_root;
    QString m_localFolder;
    QList<core::ProjectEditors::Entry> m_entries;
    std::optional<core::ProjectEditors::Entry> m_main;
    int m_search = 0; ///< the newest search; older answers are dropped
    std::function<void()> m_openSettings;
};

} // namespace gitease::ui
