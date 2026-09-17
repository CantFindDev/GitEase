#include "ui/dialogs/IdentityDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

IdentityDialog::IdentityDialog(const core::Identity &current, QWidget *parent)
    : QDialog(parent)
    , m_name(new QLineEdit(current.name, this))
    , m_email(new QLineEdit(current.email, this))
    , m_allProjects(new QCheckBox(tr("Use this for all my projects"), this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(tr("Who is saving snapshots?"));

    auto *intro = new QLabel(tr("Each snapshot records who made it, so your team can see who changed what. "
                                "This stays on your computer until you share the project."),
                             this);
    intro->setWordWrap(true);

    m_name->setPlaceholderText(tr("e.g. Ada Lovelace"));
    m_email->setPlaceholderText(tr("e.g. ada@example.com"));
    m_allProjects->setChecked(true);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Save"));

    auto *form = new QFormLayout;
    form->addRow(tr("Your name:"), m_name);
    form->addRow(tr("Your email:"), m_email);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(m_allProjects);
    layout->addWidget(m_buttons);
    setMinimumWidth(420);

    connect(m_name, &QLineEdit::textChanged, this, &IdentityDialog::validate);
    connect(m_email, &QLineEdit::textChanged, this, &IdentityDialog::validate);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    validate();
}

core::Identity IdentityDialog::identity() const
{
    return {m_name->text().trimmed(), m_email->text().trimmed()};
}

bool IdentityDialog::forAllProjects() const
{
    return m_allProjects->isChecked();
}

void IdentityDialog::validate()
{
    const core::Identity entered = identity();
    const bool emailLooksValid = entered.email.contains(QLatin1Char('@')) && !entered.email.contains(QLatin1Char(' '));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(entered.isComplete() && emailLooksValid);
}

} // namespace gitease::ui
