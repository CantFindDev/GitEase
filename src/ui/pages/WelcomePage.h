#pragma once

#include <QStringList>
#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QLabel;

namespace gitease::ui {

class GitHubSession;

class WelcomePage final : public QWidget {
    Q_OBJECT
public:
    explicit WelcomePage(GitHubSession &session, QWidget *parent = nullptr);

    void setRecentProjects(const QStringList &folders);

signals:
    void openFolderRequested();
    void downloadRequested();
    void recentProjectChosen(const QString &folder);

private:
    QListWidget *m_recentList;
    QLabel *m_recentTitle;
};

} // namespace gitease::ui
