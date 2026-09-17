#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTabWidget;

namespace gitease::core {
class GitOperation;
class IGitBackend;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class GitHubSession;

// "Download a project": pick one of your GitHub projects (or paste an address), choose where to keep it,
// and watch it download. Accepted with the downloaded folder in downloadedFolder().
class CloneDialog final : public QDialog {
    Q_OBJECT
public:
    CloneDialog(core::IGitBackend &backend, GitHubSession &session, app::AppSettings &settings, QWidget *parent = nullptr);

    QString downloadedFolder() const { return m_downloaded; }

    // "my-book" from "https://github.com/ada/my-book.git".
    static QString folderNameFromUrl(const QString &url);

private:
    void loadRepositories();
    void updateTarget();
    QString chosenUrl() const;
    QString targetFolder() const;
    void download();
    void setBusy(bool busy);

    core::IGitBackend &m_backend;
    GitHubSession &m_session;
    app::AppSettings &m_settings;
    QTabWidget *m_sources;
    QStackedWidget *m_accountPages;
    QListWidget *m_repositories;
    QLabel *m_repositoriesStatus;
    QLineEdit *m_url;
    QLineEdit *m_parentFolder;
    QLineEdit *m_folderName;
    QLabel *m_target;
    QProgressBar *m_progress;
    QLabel *m_progressText;
    QPushButton *m_download;
    QPushButton *m_cancel;
    core::GitOperation *m_running = nullptr;
    QString m_downloaded;
};

} // namespace gitease::ui
