#pragma once

#include <QDialog>

class QComboBox;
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

class Connections;
class HostSession;
class Skeleton;

// "Download a project": pick one of your projects on GitHub or a connected GitLab (or paste an address),
// choose where to keep it, and watch it download. Accepted with the downloaded folder in downloadedFolder().
class CloneDialog final : public QDialog {
    Q_OBJECT
public:
    CloneDialog(core::IGitBackend &backend, Connections &connections, app::AppSettings &settings, QWidget *parent = nullptr);

    QString downloadedFolder() const { return m_downloaded; }

    // "my-book" from "https://github.com/ada/my-book.git".
    static QString folderNameFromUrl(const QString &url);

private:
    /// The account whose projects are listed: the one chosen above the list (GitHub without a choice).
    HostSession &session() const;
    /// Lists the connected accounts to choose from; hidden while GitHub is the only one.
    void fillAccounts();
    void loadRepositories();
    void updateTarget();
    QString chosenUrl() const;
    QString targetFolder() const;
    void download();
    void setBusy(bool busy);

    core::IGitBackend &m_backend;
    Connections &m_connections;
    QComboBox *m_account;
    QLabel *m_signInText;
    QPushButton *m_signIn;
    app::AppSettings &m_settings;
    QTabWidget *m_sources;
    QStackedWidget *m_accountPages;
    QListWidget *m_repositories;
    QLabel *m_repositoriesStatus;
    Skeleton *m_repositoriesSkeleton; ///< list rows while the account's projects load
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
