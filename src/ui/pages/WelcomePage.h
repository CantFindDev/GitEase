#pragma once

#include "app/settings/RecentReposStore.h"

#include <QStringList>
#include <QWidget>

class QLabel;
class QVBoxLayout;

namespace gitease::ui {

class EmptyState;
class GitHubSession;
class PillButton;

/// The Projects screen (docs/ui/05 §9): on the left, open a project, download one, the account and
/// the guide; on the right, recent projects as cards, or a place to drop a folder when there are none.
class WelcomePage final : public QWidget {
    Q_OBJECT
public:
    explicit WelcomePage(GitHubSession &session, QWidget *parent = nullptr);

    /// Shows `projects` as the recent cards, newest first; with none, the drop area shows instead.
    void setRecentProjects(const QList<app::RecentRepo> &projects);

signals:
    void openFolderRequested();
    void downloadRequested();
    void recentProjectChosen(const QString &folder);
    /// The person asked for a project to leave the list; the window forgets it and tells us again.
    void recentProjectRemoved(const QString &folder);
    /// A folder was dragged onto the window.
    void folderDropped(const QString &folder);
    void guideRequested();

protected:
    /// A project folder dragged onto the window opens it, which is how people expect to start.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    /// Reads every sentence from the wording files. Called again whenever they are reloaded.
    void applyWording();

    /// The hosting service this build talks to. Becomes a per-host value once a second one exists
    /// (docs/02, "Hosting platforms"); it is a name shown to the user, never a key.
    static constexpr QLatin1StringView kHostName{"GitHub"};

    QLabel *m_title;
    QLabel *m_subtitle;
    PillButton *m_open;
    PillButton *m_download;
    QLabel *m_accountHint;
    PillButton *m_guide;
    QLabel *m_dropHint;
    QLabel *m_recentTitle;
    QWidget *m_recentArea;      ///< the scrolling column of recent cards
    QVBoxLayout *m_recentCards;
    EmptyState *m_empty;        ///< shown instead of the cards when there are none
    QList<app::RecentRepo> m_recent;
};

} // namespace gitease::ui
