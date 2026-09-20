#include "ui/dialogs/IdentityDialog.h"
#include "core/i18n/Localization.h"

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
    , m_allProjects(new QCheckBox(core::L(QStringLiteral("identity.useAllMyProjects")), this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(core::L(QStringLiteral("identity.whoSavingSnapshotsQuestion")));

    auto *intro = new QLabel(core::L(QStringLiteral("identity.eachSnapshotRecordsWhoMadeTeam")),
                             this);
    intro->setWordWrap(true);

    m_name->setPlaceholderText(core::L(QStringLiteral("identity.eGAdaLovelace")));
    m_email->setPlaceholderText(core::L(QStringLiteral("identity.eGAdaExampleCom")));
    m_allProjects->setChecked(true);
    m_buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("identity.save")));

    auto *form = new QFormLayout;
    form->addRow(core::L(QStringLiteral("identity.name")), m_name);
    form->addRow(core::L(QStringLiteral("identity.email")), m_email);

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
