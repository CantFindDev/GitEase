#include "ui/dialogs/AddServerDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/dialogs/PublishDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace gitease::ui {

AddServerDialog::AddServerDialog(Connections &connections, const QString &projectName, QWidget *parent)
    : QDialog(parent)
    , m_connections(connections)
    , m_makeNew(new QRadioButton(core::L(QStringLiteral("servers.addNew")), this))
    , m_byAddress(new QRadioButton(core::L(QStringLiteral("servers.addExisting")), this))
    , m_account(new QComboBox(this))
    , m_name(new QLineEdit(PublishDialog::repositoryNameFromFolder(projectName), this))
    , m_private(new Switch(core::L(QStringLiteral("servers.private")), this))
    , m_address(new QLineEdit(this))
    , m_problem(new QLabel(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(core::L(QStringLiteral("servers.addTitle")));
    auto *intro = new QLabel(core::L(QStringLiteral("servers.addIntro")), this);
    intro->setWordWrap(true);
    for (HostSession *session : m_connections.sessions()) {
        if (!session->isSignedIn() || !session->host().hasApi())
            continue; // a plain Git server can't make projects
        m_account->addItem(themeIcon(session->host().iconName()),
                           core::L(QStringLiteral("download.accountOnHost"),
                                   {{QStringLiteral("host"), session->host().displayName()}, {QStringLiteral("account"), session->user().login}}),
                           session->host().id());
    }
    m_private->setChecked(true);
    m_address->setPlaceholderText(core::L(QStringLiteral("servers.addressPlaceholder")));
    m_problem->setWordWrap(true);
    m_problem->setForegroundRole(QPalette::PlaceholderText);
    m_buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("servers.addButton")));

    auto *newForm = new QFormLayout;
    newForm->setContentsMargins(themeSpace(QStringLiteral("xl")), 0, 0, 0);
    newForm->addRow(core::L(QStringLiteral("servers.account")), m_account);
    newForm->addRow(core::L(QStringLiteral("servers.name")), m_name);
    newForm->addRow(QString(), m_private);
    auto *addressForm = new QFormLayout;
    addressForm->setContentsMargins(themeSpace(QStringLiteral("xl")), 0, 0, 0);
    addressForm->addRow(core::L(QStringLiteral("servers.address")), m_address);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(intro);
    layout->addWidget(m_makeNew);
    layout->addLayout(newForm);
    layout->addWidget(m_byAddress);
    layout->addLayout(addressForm);
    layout->addWidget(m_problem);
    layout->addStretch();
    layout->addWidget(m_buttons);
    setMinimumWidth(500);

    // Without a connected account there is nothing to make a project on: an address is the only way.
    const bool canMake = m_account->count() > 0;
    m_makeNew->setEnabled(canMake);
    (canMake ? m_makeNew : m_byAddress)->setChecked(true);
    connect(m_makeNew, &QRadioButton::toggled, this, &AddServerDialog::update);
    connect(m_name, &QLineEdit::textChanged, this, &AddServerDialog::update);
    connect(m_address, &QLineEdit::textChanged, this, [this] {
        if (!m_address->text().isEmpty())
            m_byAddress->setChecked(true);
        update();
    });
    connect(m_buttons, &QDialogButtonBox::accepted, this, &AddServerDialog::finish);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    update();
}

void AddServerDialog::update()
{
    const bool makeNew = m_makeNew->isChecked();
    m_account->setEnabled(makeNew);
    m_name->setEnabled(makeNew);
    m_private->setEnabled(makeNew);
    m_address->setEnabled(!makeNew);
    QString hint;
    if (!m_makeNew->isEnabled())
        hint = core::L(QStringLiteral("servers.connectFirst"));
    m_problem->setText(hint);
    m_problem->setVisible(!hint.isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(makeNew ? !m_name->text().trimmed().isEmpty()
                                                                : !m_address->text().trimmed().isEmpty());
}

void AddServerDialog::finish()
{
    if (m_byAddress->isChecked()) {
        m_url = m_address->text().trimmed();
        accept();
        return;
    }
    HostSession *session = m_connections.forHost(m_account->currentData().toString());
    const std::unique_ptr<core::IHostApi> api = session ? session->api() : nullptr;
    if (!api) {
        m_problem->setText(core::L(QStringLiteral("download.couldntReadSignTrySigningOut")));
        m_problem->show();
        return;
    }
    const QString name = PublishDialog::repositoryNameFromFolder(m_name->text().trimmed());
    const QString host = session->host().displayName();
    m_buttons->setEnabled(false);
    m_problem->setText(core::L(QStringLiteral("publish.creatingOnHost"), {{QStringLiteral("name"), name}, {QStringLiteral("host"), host}}));
    m_problem->show();
    QPointer<AddServerDialog> self(this);
    api->createRepository(name, QString(), m_private->isChecked(), this, [self, name, host](const core::HostRepository &made, const core::HostError &error) {
        if (!self)
            return;
        self->m_buttons->setEnabled(true);
        if (error.isError()) {
            self->m_problem->setText(error.kind == core::HostError::Kind::NameTaken
                                         ? core::L(QStringLiteral("publish.nameTakenOnHost"), {{QStringLiteral("name"), name}, {QStringLiteral("host"), host}})
                                         : core::L(QStringLiteral("publish.hostCouldntCreate"), {{QStringLiteral("host"), host}, {QStringLiteral("message"), error.message}}));
            return;
        }
        self->m_url = made.cloneUrl;
        self->m_label = host;
        self->accept();
    });
}

} // namespace gitease::ui
