#pragma once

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

    // Shows `folders` as the recent list, newest first; an empty list hides the section.
    void setRecentProjects(const QStringList &folders);

signals:
    void openFolderRequested();
    void downloadRequested();
    void recentProjectChosen(const QString &folder);

private:
    // Reads every sentence from the wording files. Called again whenever they are reloaded.
    void applyWording();

    // The hosting service this build talks to. Becomes a per-host value once a second one exists
    // (docs/02, "Hosting platforms"); it is a name shown to the user, never a key.
    static constexpr QLatin1StringView kHostName{"GitHub"};

    QLabel *m_title;
    QLabel *m_subtitle;
    QPushButton *m_open;
    QPushButton *m_download;
    QLabel *m_accountHint;
    QListWidget *m_recentList;
    QLabel *m_recentTitle;
};

} // namespace gitease::ui
