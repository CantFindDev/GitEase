#pragma once

#include "app/settings/RecentReposStore.h"

#include <QStringList>
#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QLabel;
class QPushButton;

namespace gitease::ui {

class GitHubSession;

// The first screen: open a project, download one, sign in, or pick a recent project.
class WelcomePage final : public QWidget {
    Q_OBJECT
public:
    explicit WelcomePage(GitHubSession &session, QWidget *parent = nullptr);

    // Shows `projects` as the recent list, newest first; an empty list hides the section.
    void setRecentProjects(const QList<app::RecentRepo> &projects);

signals:
    void openFolderRequested();
    void downloadRequested();
    void recentProjectChosen(const QString &folder);
    // The person asked for a project to leave the list; the window forgets it and tells us again.
    void recentProjectRemoved(const QString &folder);
    // A folder was dragged onto the window.
    void folderDropped(const QString &folder);
    void guideRequested();

protected:
    // A project folder dragged onto the window opens it, which is how people expect to start.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    // Reads every sentence from the wording files. Called again whenever they are reloaded.
    void applyWording();
    // One row: the project's name, where it is, when it was last opened, and a way to forget it.
    QWidget *buildRecentRow(const app::RecentRepo &project);

    // The hosting service this build talks to. Becomes a per-host value once a second one exists
    // (docs/02, "Hosting platforms"); it is a name shown to the user, never a key.
    static constexpr QLatin1StringView kHostName{"GitHub"};

    QLabel *m_title;
    QLabel *m_subtitle;
    QPushButton *m_open;
    QPushButton *m_download;
    QLabel *m_accountHint;
    QPushButton *m_guide;
    QLabel *m_dropHint;
    QListWidget *m_recentList;
    QLabel *m_recentTitle;
    QList<app::RecentRepo> m_recent;
};

} // namespace gitease::ui
