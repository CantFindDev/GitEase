#pragma once

#include "core/actions/Action.h"

#include <QDialog>
#include <QHash>

class QComboBox;
class QLineEdit;

namespace gitease::ui {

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
    QHash<QString, QLineEdit *> m_asked;
    QHash<QString, QComboBox *> m_picked;
};

} // namespace gitease::ui
