#include "ui/dialogs/ConnectServerDialog.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The kinds of server, as the dropdown keeps them.
enum ServerKind { OwnGitLab, GitHubServer, GitServer };

} // namespace

ConnectServerDialog::ConnectServerDialog(std::function<bool(const QString &hostId)> isConnected, QWidget *parent, const QUrl &suggested,
                                         bool gitLabOnly)
    : QDialog(parent)
    , m_isConnected(std::move(isConnected))
    , m_kind(new QComboBox(this))
    , m_kindHint(new QLabel(this))
    , m_address(new QLineEdit(this))
    , m_appId(new QLineEdit(this))
    , m_problem(new QLabel(this))
    , m_httpWarning(new QLabel(core::L(QStringLiteral("connectServer.httpWarning")), this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(core::L(gitLabOnly ? QStringLiteral("connectServer.gitLabTitle") : QStringLiteral("connectServer.title")));
    auto *intro = new QLabel(core::L(gitLabOnly ? QStringLiteral("connectServer.gitLabIntro") : QStringLiteral("connectServer.intro")), this);
    intro->setWordWrap(true);

    m_kind->addItem(themeIcon(QStringLiteral("gitlab")), core::L(QStringLiteral("connectServer.ownServer")), OwnGitLab);
    if (!gitLabOnly) {
        m_kind->addItem(themeIcon(QStringLiteral("github")), core::L(QStringLiteral("connectServer.gitHubServer")), GitHubServer);
        m_kind->addItem(themeIcon(QStringLiteral("server")), core::L(QStringLiteral("connectServer.gitServer")), GitServer);
    }
    m_kindHint->setWordWrap(true);
    m_kindHint->setForegroundRole(QPalette::PlaceholderText);
    m_address->setPlaceholderText(core::L(QStringLiteral("connectServer.addressPlaceholder")));
    m_address->setToolTip(core::L(QStringLiteral("connectServer.addressHint")));
    m_appId->setPlaceholderText(core::L(QStringLiteral("connectServer.appIdPlaceholder")));
    m_appId->setToolTip(core::L(QStringLiteral("connectServer.appIdHint")));
    m_problem->setWordWrap(true);
    m_problem->setForegroundRole(QPalette::PlaceholderText);
    m_httpWarning->setWordWrap(true);
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        QPalette themed = m_httpWarning->palette();
        themed.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.notice.warning")));
        m_httpWarning->setPalette(themed);
    });
    // Its room is kept while hidden, so the window never has to grow (and squeeze the form) for it.
    QSizePolicy keepRoom = m_httpWarning->sizePolicy();
    keepRoom.setRetainSizeWhenHidden(true);
    m_httpWarning->setSizePolicy(keepRoom);
    QPalette warning = m_httpWarning->palette();
    warning.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.notice.warning")));
    m_httpWarning->setPalette(warning);
    m_buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("connectServer.next")));

    m_form = new QFormLayout;
    m_form->setSpacing(themeSpace(QStringLiteral("sm")));
    m_form->addRow(core::L(QStringLiteral("connectServer.kind")), m_kind);
    m_form->addRow(QString(), m_kindHint);
    m_form->addRow(core::L(QStringLiteral("connectServer.address")), m_address);
    m_form->addRow(core::L(QStringLiteral("connectServer.appId")), m_appId);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(intro);
    layout->addLayout(m_form);
    layout->addWidget(m_httpWarning);
    layout->addWidget(m_problem);
    layout->addStretch();
    layout->addWidget(m_buttons);
    setMinimumWidth(520);

    connect(m_kind, &QComboBox::currentIndexChanged, this, &ConnectServerDialog::update);
    connect(m_address, &QLineEdit::textChanged, this, &ConnectServerDialog::update);
    connect(m_appId, &QLineEdit::textChanged, this, &ConnectServerDialog::update);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (!suggested.isEmpty())
        m_address->setText(suggested.toString());
    update();
}

core::Host ConnectServerDialog::host() const
{
    const QString typed = m_address->text().trimmed();
    if (typed.isEmpty() || typed.contains(QLatin1Char(' ')))
        return {};
    // However the server is reached: a name, an IP address, a port, http or https.
    const QUrl address = core::Host::addressFrom(typed);
    const QString appId = m_appId->text().trimmed();
    const int kind = m_kind->currentData().toInt();
    const core::Host host = kind == GitServer      ? core::Host::gitServer(address)
                            : kind == GitHubServer ? core::Host::gitHubServer(address, appId)
                                                   : core::Host::gitLab(address, appId);
    if (host.isGitHubCom() || host.id() == QLatin1StringView("gitlab.com"))
        return {}; // those have their own rows, not servers of their own
    return host.isValid() ? host : core::Host();
}

void ConnectServerDialog::update()
{
    const int kind = m_kind->currentData().toInt();
    m_kindHint->setText(core::L(kind == GitServer      ? QStringLiteral("connectServer.gitServerHint")
                                : kind == GitHubServer ? QStringLiteral("connectServer.gitHubServerHint")
                                                       : QStringLiteral("connectServer.ownServerHint")));
    // A plain Git server has no application: its user name and password come on the next page.
    m_form->setRowVisible(m_appId, kind != GitServer);
    if (m_form->isRowVisible(m_appId) != m_appIdShown) {
        m_appIdShown = m_form->isRowVisible(m_appId);
        resize(width(), sizeHint().height()); // fit the row that came or went, no gap left behind
    }
    const core::Host chosen = host();
    m_httpWarning->setVisible(chosen.isValid() && chosen.isPlainHttp());
    const QString site = core::Host::addressFrom(m_address->text()).host().toLower();
    QString problem;
    if (site == QLatin1StringView("github.com") || site == QLatin1StringView("gitlab.com"))
        problem = core::L(QStringLiteral("connectServer.ownRow"), {{QStringLiteral("host"), site == QLatin1StringView("github.com") ? QStringLiteral("GitHub") : QStringLiteral("GitLab")}});
    else if (!m_address->text().trimmed().isEmpty() && !chosen.isValid())
        problem = core::L(QStringLiteral("connectServer.badAddress"));
    else if (chosen.isValid() && m_isConnected && m_isConnected(chosen.id()))
        problem = core::L(QStringLiteral("connectServer.alreadyConnected"), {{QStringLiteral("host"), chosen.id()}});
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(chosen.isValid() && problem.isEmpty());
}

std::optional<core::Host> ConnectServerDialog::ask(std::function<bool(const QString &hostId)> isConnected, QWidget *parent,
                                                   const QUrl &suggested, bool gitLabOnly)
{
    ConnectServerDialog dialog(std::move(isConnected), parent, suggested, gitLabOnly);
    if (dialog.exec() != QDialog::Accepted || !dialog.host().isValid())
        return std::nullopt;
    return dialog.host();
}

} // namespace gitease::ui
