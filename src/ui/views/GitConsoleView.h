#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace gitease::core {
class GitOperation;
class IGitBackend;
}

namespace gitease::ui {

// "Run a Git command" in the Help tab, for people who know Git. Before anything that changes the
// project, GitEase takes a safety backup; commands that can lose work need a typed confirmation.
class GitConsoleView final : public QWidget {
    Q_OBJECT
public:
    explicit GitConsoleView(core::IGitBackend &backend, QWidget *parent = nullptr);

private:
    void run();
    void append(const QString &text, const QColor &color = {});
    void setRunning(bool running);
    bool eventFilter(QObject *watched, QEvent *event) override;

    core::IGitBackend &m_backend;
    QPlainTextEdit *m_output;
    QLineEdit *m_input;
    QPushButton *m_run;
    QPushButton *m_stop;
    QLabel *m_hint;
    core::GitOperation *m_running = nullptr;
    QStringList m_history;
    int m_historyPosition = 0;
};

} // namespace gitease::ui
