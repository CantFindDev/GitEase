#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class GitHubSession;

// "Publish to GitHub": creates the online project on the signed-in account (private unless chosen
// otherwise) and uploads the current version.
class PublishDialog final : public QDialog {
    Q_OBJECT
public:
    PublishDialog(core::IGitBackend &backend, GitHubSession &session, QWidget *parent = nullptr);

    // A name GitHub accepts, from a folder name: "My Book (draft)" -> "My-Book-draft".
    static QString repositoryNameFromFolder(const QString &folderName);

private:
    void publish();
    void setBusy(bool busy, const QString &text = {});

    core::IGitBackend &m_backend;
    GitHubSession &m_session;
    QLineEdit *m_name;
    QLineEdit *m_description;
    QRadioButton *m_private;
    QRadioButton *m_public;
    QLabel *m_account;
    QLabel *m_problem;
    QProgressBar *m_progress;
    QLabel *m_progressText;
    QPushButton *m_publish;
    QPushButton *m_cancel;
    bool m_busy = false;
};

} // namespace gitease::ui
