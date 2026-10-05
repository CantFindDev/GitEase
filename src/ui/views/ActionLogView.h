#pragma once

#include <QWidget>

class QListWidget;
class QStackedWidget;

namespace gitease::core {
class RepositoryState;
}

namespace gitease::ui {

class EmptyState;

/// "What GitEase did here": the project's action log as card rows, newest first (docs/05).
/// Read-only; it reads the log again whenever it is shown and after each status change while visible.
class ActionLogView final : public QWidget {
    Q_OBJECT
public:
    explicit ActionLogView(const core::RepositoryState &state, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    /// Fills the list from the log on disk.
    void reload();

    const core::RepositoryState &m_state;
    QStackedWidget *m_pages;
    QListWidget *m_list;
    EmptyState *m_empty;
};

} // namespace gitease::ui
