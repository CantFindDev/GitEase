#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class Connections;
class HostSession;

// "Publish": creates the online project on the chosen account, GitHub or a connected GitLab (private
// unless chosen otherwise), and uploads the current version.
class PublishDialog final : public QDialog {
    Q_OBJECT
public:
    PublishDialog(core::IGitBackend &backend, Connections &connections, QWidget *parent = nullptr);

    // A name GitHub and GitLab accept, from a folder name: "My Book (draft)" -> "My-Book-draft".
    static QString repositoryNameFromFolder(const QString &folderName);

private:
    /// The account the project goes to: the one chosen under "Where".
    HostSession &session() const;
    /// Says on which account it will be made, and puts the host's name in the wording.
    void showAccount();
    void publish();
    void setBusy(bool busy, const QString &text = {});

    core::IGitBackend &m_backend;
    Connections &m_connections;
    QComboBox *m_where;
    QLabel *m_nameLabel;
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
