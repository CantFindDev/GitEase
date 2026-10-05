#pragma once

#include "core/model/Identity.h"

#include <QDialog>

class QDialogButtonBox;
class QLineEdit;

namespace gitease::ui {

// Asks for the name and email recorded with each snapshot; they are saved for the active profile.
class IdentityDialog final : public QDialog {
    Q_OBJECT
public:
    IdentityDialog(const core::Identity &current, QWidget *parent = nullptr);

    core::Identity identity() const;

private:
    void validate();

    QLineEdit *m_name;
    QLineEdit *m_email;
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
