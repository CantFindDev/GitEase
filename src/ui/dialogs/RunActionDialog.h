#pragma once

#include "core/actions/Action.h"

#include <QDialog>
#include <QHash>

class QComboBox;
class QLabel;
class QLineEdit;

namespace gitease::ui {

class NoticeBar;
class PillButton;

/// "Run this action?" (docs/15): the commands it runs in order, a field for every value it asks for,
/// and a warning naming the commands that can throw work away or change what others have.
class RunActionDialog final : public QDialog {
    Q_OBJECT
public:
    explicit RunActionDialog(const core::Action &action, QWidget *parent = nullptr);

    /// What was filled in for each value the action asks for, by name.
    QHash<QString, QString> answers() const;

    /// One line describing `step`: the command as written, then how it runs ("for each …", "only if …").
    static QString describeStep(const core::ActionStep &step);

private:
    /// Colours the risky steps and words the warning for the answers as they are now: an answer can make a
    /// step riskier ("-D" in "branch {how} old"), and the action may not go beyond what this window said.
    void showRisks();

    core::Action m_action;
    QHash<QString, QLineEdit *> m_asked;
    QHash<QString, QComboBox *> m_picked;
    QList<QLabel *> m_stepLines;
    NoticeBar *m_warning = nullptr;
    QLabel *m_changes = nullptr;
    PillButton *m_run = nullptr;
};

} // namespace gitease::ui
