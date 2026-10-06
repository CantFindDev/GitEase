#include "ui/dialogs/ConnectGitLabDialog.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace gitease::ui {

ConnectGitLabDialog::ConnectGitLabDialog(std::function<bool(const QString &hostId)> isConnected, QWidget *parent, const QUrl &suggested)
    : QDialog(parent)
    , m_isConnected(std::move(isConnected))
    , m_gitLabCom(new QRadioButton(core::L(QStringLiteral("connectGitLab.gitlabCom")), this))
    , m_ownServer(new QRadioButton(core::L(QStringLiteral("connectGitLab.ownServer")), this))
    , m_address(new QLineEdit(this))
    , m_appId(new QLineEdit(this))
    , m_problem(new QLabel(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(core::L(QStringLiteral("connectGitLab.title")));
    auto *intro = new QLabel(core::L(QStringLiteral("connectGitLab.intro")), this);
    intro->setWordWrap(true);
    m_gitLabCom->setChecked(true);
    m_address->setPlaceholderText(core::L(QStringLiteral("connectGitLab.addressPlaceholder")));
    m_address->setToolTip(core::L(QStringLiteral("connectGitLab.addressHint")));
    m_appId->setToolTip(core::L(QStringLiteral("connectGitLab.appIdHint")));
    m_problem->setWordWrap(true);
    m_problem->setForegroundRole(QPalette::PlaceholderText);
    auto *appIdHint = new QLabel(core::L(QStringLiteral("connectGitLab.appIdHint")), this);
    appIdHint->setWordWrap(true);
    appIdHint->setForegroundRole(QPalette::PlaceholderText);
    m_buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("connectGitLab.next")));

    auto *server = new QFormLayout;
    server->setContentsMargins(themeSpace(QStringLiteral("xl")), 0, 0, 0);
    server->addRow(core::L(QStringLiteral("connectGitLab.address")), m_address);
    server->addRow(core::L(QStringLiteral("connectGitLab.appId")), m_appId);
    server->addRow(QString(), appIdHint);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(intro);
    layout->addWidget(m_gitLabCom);
    layout->addWidget(m_ownServer);
    layout->addLayout(server);
    layout->addWidget(m_problem);
    layout->addStretch();
    layout->addWidget(m_buttons);
    setMinimumWidth(460);

    connect(m_gitLabCom, &QRadioButton::toggled, this, &ConnectGitLabDialog::update);
    connect(m_address, &QLineEdit::textChanged, this, [this] {
        if (!m_address->text().isEmpty())
            m_ownServer->setChecked(true);
        update();
    });
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (!suggested.isEmpty())
        m_address->setText(suggested.toString()); // also chooses "own server"
    update();
}

core::Host ConnectGitLabDialog::host() const
{
    if (m_gitLabCom->isChecked())
        return core::Host::gitLab(QUrl(QStringLiteral("https://gitlab.com")), core::Host::gitLabComClientId());
    const QString typed = m_address->text().trimmed();
    if (typed.isEmpty() || typed.contains(QLatin1Char(' ')))
        return {};
    const core::Host host = core::Host::gitLab(QUrl(typed), m_appId->text().trimmed());
    // A host name has a dot ("gitlab.example.com"), or is a machine on the local network with a port.
    return host.isValid() && (host.id().contains(QLatin1Char('.')) || host.address().port() > 0) ? host : core::Host();
}

void ConnectGitLabDialog::update()
{
    const bool own = m_ownServer->isChecked();
    m_address->setEnabled(own);
    m_appId->setEnabled(own);
    const core::Host chosen = host();
    QString problem;
    if (own && !m_address->text().trimmed().isEmpty() && !chosen.isValid())
        problem = core::L(QStringLiteral("connectGitLab.badAddress"));
    else if (chosen.isValid() && m_isConnected && m_isConnected(chosen.id()))
        problem = core::L(QStringLiteral("connectGitLab.alreadyConnected"), {{QStringLiteral("host"), chosen.displayName()}});
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(chosen.isValid() && problem.isEmpty());
}

std::optional<core::Host> ConnectGitLabDialog::ask(std::function<bool(const QString &hostId)> isConnected, QWidget *parent,
                                                   const QUrl &suggested)
{
    ConnectGitLabDialog dialog(std::move(isConnected), parent, suggested);
    if (dialog.exec() != QDialog::Accepted || !dialog.host().isValid())
        return std::nullopt;
    return dialog.host();
}

} // namespace gitease::ui
