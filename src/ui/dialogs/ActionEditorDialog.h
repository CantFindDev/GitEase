#pragma once

#include "core/actions/Action.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

namespace gitease::ui {

/// Making or changing an action (docs/15): its name, the values it uses (asked when it runs, picked
/// from a list, or a fixed list), and its git commands in order, each able to repeat over a list, keep
/// its output under a name, run only after the previous step worked or failed, and keep going on
/// failure. What is wrong is listed as it is typed, and saving waits until nothing is.
class ActionEditorDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ActionEditorDialog(const core::Action &action, QWidget *parent = nullptr);

    /// The action as edited.
    core::Action action() const { return m_action; }

private:
    /// Rows for every value and step, from m_action.
    void rebuild();
    /// The rows' contents back into m_action.
    void readRows();
    /// Lists what is wrong and enables Save when nothing is.
    void updateProblems();

    core::Action m_action;
    QLineEdit *m_name;
    QLineEdit *m_description;
    QWidget *m_valuesCard;
    QVBoxLayout *m_values;
    QWidget *m_stepsCard;
    QVBoxLayout *m_steps;
    QLabel *m_problems;
    QPushButton *m_save;
    bool m_rebuilding = false;
};

} // namespace gitease::ui
