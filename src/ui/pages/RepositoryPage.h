#pragma once

#include <QWidget>

class QLabel;
class QListView;
class QPushButton;

namespace gitease::core {
class RepositoryState;
}

namespace gitease::ui {

// The open project: its name, warnings, and the list of changed files.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    explicit RepositoryPage(core::RepositoryState &state, QWidget *parent = nullptr);

signals:
    void showFolderRequested();

private:
    void onOpened();
    void onStatusChanged();

    core::RepositoryState &m_state;
    QLabel *m_projectName;
    QLabel *m_projectPath;
    QLabel *m_warning;
    QLabel *m_summary;
    QListView *m_files;
    QLabel *m_emptyState;
};

} // namespace gitease::ui
