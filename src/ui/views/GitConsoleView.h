#pragma once

#include <QWidget>

class QCompleter;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace gitease::app {
class AppSettings;
}

namespace gitease::core {
class GitOperation;
class IGitBackend;
struct GitCommand;
}

namespace gitease::ui {

// "Run a Git command" in the Help tab, for people who know Git. Before anything that changes the
// project, GitEase takes a safety backup; commands that can lose work need a typed confirmation.
class GitConsoleView final : public QWidget {
    Q_OBJECT
public:
    GitConsoleView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent = nullptr);

private:
    void run();
    /// Writes a command one of GitEase's own actions runs, under the action's name when it changes.
    void echo(const QString &action, const core::GitCommand &command);
    /// Writes git's answer with its own colours (git runs with color.ui=always here), in theme colours.
    void appendColoured(const QString &text);
    /// Reads the project's earlier command lines (kept per computer, docs/01).
    void loadHistory();
    /// Offers subcommands for the first word and version names or changed files after it.
    void suggest();
    /// Puts the chosen suggestion in place of the word being typed.
    void insertCompletion(const QString &completion);
    /// Reads the version names the suggestions offer.
    void showEvent(QShowEvent *event) override;
    void append(const QString &text, const QColor &color = {});
    void setRunning(bool running);
    bool eventFilter(QObject *watched, QEvent *event) override;

    core::IGitBackend &m_backend;
    app::AppSettings &m_settings;
    QString m_lastEchoedAction; ///< the action the last echoed command belonged to
    QPlainTextEdit *m_output;
    QLineEdit *m_input;
    QPushButton *m_run;
    QPushButton *m_stop;
    QLabel *m_hint;
    core::GitOperation *m_running = nullptr;
    QStringList m_history;
    QStringList m_versionNames;  ///< for the suggestions, read when the console is shown
    QCompleter *m_completer = nullptr;
    int m_historyPosition = 0;
};

} // namespace gitease::ui
