#pragma once

#include <QDialog>

class QListWidget;
class QPushButton;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

/// "Files this project leaves out" (docs/04): the lines GitEase wrote into .gitignore, each of which
/// can be taken back out, and the lines written by hand or by other tools, shown but not changed.
class LeftOutDialog final : public QDialog {
    Q_OBJECT
public:
    LeftOutDialog(core::IGitBackend &backend, QWidget *parent = nullptr);

private:
    /// Reads .gitignore again and fills both lists.
    void reload();
    /// Takes the selected GitEase lines out of the list, as a snapshot of its own.
    void removeSelected();

    core::IGitBackend &m_backend;
    QListWidget *m_ours;
    QListWidget *m_theirs;
    QPushButton *m_remove;
};

} // namespace gitease::ui
