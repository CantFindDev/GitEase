#pragma once

#include "core/actions/Action.h"

#include <QList>
#include <QWidget>

class QPlainTextEdit;
class QVBoxLayout;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class EmptyState;

/// The Actions section (docs/15, Advanced mode only): the project's saved chains of git commands,
/// shared with the team, each with Run, Edit and a menu; what the last one did is shown underneath.
class ActionsView final : public QWidget {
    Q_OBJECT
public:
    explicit ActionsView(core::IGitBackend &backend, QWidget *parent = nullptr);

    /// The project's actions, by name.
    const QList<core::Action> &actions() const { return m_actions; }
    /// Asks "Run this action?" for the action `id` and runs it when confirmed.
    void run(const QString &id);
    /// Opens the editor for a new action.
    void newAction();

private:
    /// Reads the actions again when the shared history changed.
    void reload(bool always = false);
    /// Rebuilds the cards from m_actions.
    void rebuild();
    /// Opens the editor for `action` and saves what comes back.
    void edit(const core::Action &action);
    /// Asks, then removes `action` for everyone.
    void remove(const core::Action &action);
    /// Writes `action` to a file the person chooses, to hand to someone outside the project.
    void saveAsFile(const core::Action &action);
    /// Reads actions from files the person chooses; each opens in the editor before it is added.
    void addFromFile();
    /// The menu every card has, on its ⋯ button and on right-click.
    void showMenu(const core::Action &action, const QPoint &globalPosition);
    /// Adds what one command did to the log.
    void appendOutput(const core::Action &action, const core::ActionOutput &output);

    core::IGitBackend &m_backend;
    QList<core::Action> m_actions;
    QString m_loadedFor;
    QWidget *m_scroll;
    QWidget *m_list;
    QVBoxLayout *m_rows;
    EmptyState *m_empty;
    QPlainTextEdit *m_log;
};

} // namespace gitease::ui
