#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QDialogButtonBox;

namespace gitease::ui {

class Switch;

class Connections;

/// "Add a server" (docs/14): a new project on one of the profile's connected accounts (GitHub or a
/// GitLab), made here, or a project already online at an address. Accepted with its address and the
/// name to show for it; adding it to the project is the caller's.
class AddServerDialog final : public QDialog {
    Q_OBJECT
public:
    /// `projectName` suggests the new project's name.
    AddServerDialog(Connections &connections, const QString &projectName, QWidget *parent = nullptr);

    QString url() const { return m_url; }
    QString label() const { return m_label; }

private:
    /// Greys what the chosen way doesn't need and says what is missing.
    void update();
    /// Makes the new project (or takes the address) and accepts.
    void finish();

    Connections &m_connections;
    QRadioButton *m_makeNew;
    QRadioButton *m_byAddress;
    QComboBox *m_account;
    QLineEdit *m_name;
    Switch *m_private;
    QLineEdit *m_address;
    QLabel *m_problem;
    QDialogButtonBox *m_buttons;
    QString m_url;
    QString m_label;
};

} // namespace gitease::ui
