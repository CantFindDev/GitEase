#include "ui/dialogs/PublishDialog.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include "core/host/Host.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/theme/Icons.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace gitease::ui {

PublishDialog::PublishDialog(core::IGitBackend &backend, Connections &connections, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_connections(connections)
    , m_where(new QComboBox(this))
    , m_nameLabel(new QLabel(this))
    , m_name(new QLineEdit(this))
    , m_description(new QLineEdit(this))
    , m_private(new QRadioButton(core::L(QStringLiteral("publish.privateOnlyPeopleInviteSeeRecommended")), this))
    , m_public(new QRadioButton(core::L(QStringLiteral("publish.publicAnyoneInternetSee")), this))
    , m_account(new QLabel(this))
    , m_problem(new QLabel(this))
    , m_progress(new QProgressBar(this))
    , m_progressText(new QLabel(this))
    , m_publish(new QPushButton(core::L(QStringLiteral("publish.publish")), this))
    , m_cancel(new QPushButton(core::L(QStringLiteral("publish.cancel")), this))
{
    setWindowTitle(core::L(QStringLiteral("publish.title")));

    auto *intro = new QLabel(core::L(QStringLiteral("publish.putProjectOnlineItsBackedUp")), this);
    intro->setWordWrap(true);

    m_name->setText(repositoryNameFromFolder(QFileInfo(backend.state()->root()).fileName()));
    m_description->setPlaceholderText(core::L(QStringLiteral("publish.optionalEGIllustrationsSpringBook")));
    m_private->setChecked(true);
    auto *visibility = new QButtonGroup(this);
    visibility->addButton(m_private);
    visibility->addButton(m_public);
    auto *visibilityBox = new QVBoxLayout;
    visibilityBox->addWidget(m_private);
    visibilityBox->addWidget(m_public);

    for (HostSession *each : m_connections.sessions()) {
        if (!each->host().hasApi())
            continue; // a plain Git server can't make projects
        m_where->addItem(themeIcon(each->host().iconName()),
                         each->host().displayName(), each->host().id());
    }
    // The first account signed in is offered first.
    for (int i = 0; i < m_where->count(); ++i) {
        const HostSession *each = m_connections.forHost(m_where->itemData(i).toString());
        if (each && each->isSignedIn()) {
            m_where->setCurrentIndex(i);
            break;
        }
    }
    connect(m_where, &QComboBox::currentIndexChanged, this, &PublishDialog::showAccount);

    auto *form = new QFormLayout;
    if (m_where->count() > 1)
        form->addRow(core::L(QStringLiteral("publish.where")), m_where);
    else
        m_where->hide();
    form->addRow(m_nameLabel, m_name);
    form->addRow(core::L(QStringLiteral("publish.description")), m_description);
    form->addRow(core::L(QStringLiteral("publish.whoSee")), visibilityBox);

    m_account->setForegroundRole(QPalette::PlaceholderText);
    m_account->setWordWrap(true);
    m_problem->setWordWrap(true);
    m_problem->setStyleSheet(QStringLiteral("color: %1;")
                                 .arg(themeColor(QStringLiteral("color.problem")).name()));
    m_problem->hide();
    m_progress->setRange(0, 100);
    m_progress->hide();
    m_progressText->hide();

    m_publish->setDefault(true);
    connect(m_publish, &QPushButton::clicked, this, &PublishDialog::publish);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_name, &QLineEdit::textChanged, this, [this] {
        m_problem->hide();
        m_publish->setEnabled(!m_busy && !m_name->text().trimmed().isEmpty());
    });
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_publish);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addSpacing(8);
    layout->addLayout(form);
    layout->addWidget(m_account);
    layout->addWidget(m_problem);
    layout->addStretch();
    layout->addWidget(m_progress);
    layout->addWidget(m_progressText);
    layout->addLayout(buttons);
    setMinimumWidth(560);

    connect(&m_connections, &Connections::changed, this, &PublishDialog::showAccount);
    showAccount();
}

HostSession &PublishDialog::session() const
{
    HostSession *chosen = m_connections.forHost(m_where->currentData().toString());
    return chosen ? *chosen : m_connections.gitHub();
}

void PublishDialog::showAccount()
{
    const HostSession &account = session();
    const QString host = account.host().displayName();
    m_nameLabel->setText(core::L(QStringLiteral("publish.nameOnHost"), {{QStringLiteral("host"), host}}));
    m_account->setText(account.isSignedIn()
                           ? core::L(QStringLiteral("publish.createdOnAccount"), {{QStringLiteral("host"), host}, {QStringLiteral("account"), account.user().login}})
                           : core::L(QStringLiteral("publish.signInFirst"), {{QStringLiteral("host"), host}}));
}

QString PublishDialog::repositoryNameFromFolder(const QString &folderName)
{
    QString name = folderName;
    name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("-"));
    name.replace(QRegularExpression(QStringLiteral("-{2,}")), QStringLiteral("-"));
    while (name.startsWith(QLatin1Char('-')) || name.startsWith(QLatin1Char('.')))
        name.remove(0, 1);
    while (name.endsWith(QLatin1Char('-')))
        name.chop(1);
    return name.isEmpty() ? QStringLiteral("my-project") : name.left(100);
}

void PublishDialog::publish()
{
    HostSession &account = session();
    const QVariantMap host{{QStringLiteral("host"), account.host().displayName()}};
    if (!SignInDialog::ensureSignedIn(account, this, core::L(QStringLiteral("publish.needsAccount"), host)))
        return;
    const std::unique_ptr<core::IHostApi> api = account.api();
    if (!api) {
        m_problem->setText(core::L(QStringLiteral("publish.giteaseCouldntReadSignSignOut")));
        m_problem->show();
        return;
    }
    const QString name = repositoryNameFromFolder(m_name->text().trimmed());
    m_name->setText(name);
    setBusy(true, core::L(QStringLiteral("publish.creatingOnHost"), {{QStringLiteral("name"), name}, {QStringLiteral("host"), host.value(QStringLiteral("host"))}}));

    QPointer<PublishDialog> self(this);
    QPointer<HostSession> guarded(&account);
    api->createRepository(name, m_description->text().trimmed(), m_private->isChecked(), this,
                          [self, name, host, guarded](const core::HostRepository &repository, const core::HostError &error) {
        if (!self)
            return;
        if (error.isError()) {
            self->setBusy(false);
            switch (error.kind) {
            case core::HostError::Kind::NameTaken:
                self->m_problem->setText(core::L(QStringLiteral("publish.nameTakenOnHost"), {{QStringLiteral("name"), name}, {QStringLiteral("host"), host.value(QStringLiteral("host"))}}));
                break;
            case core::HostError::Kind::Offline:
                self->m_problem->setText(core::L(QStringLiteral("session.couldntReachHost"), host));
                break;
            case core::HostError::Kind::SignedOut:
                if (guarded)
                    guarded->signOut();
                self->m_problem->setText(core::L(QStringLiteral("publish.signInExpired"), host));
                break;
            case core::HostError::Kind::NoPermission:
                self->m_problem->setText(core::L(QStringLiteral("publish.hostDidntAllow"), {{QStringLiteral("host"), host.value(QStringLiteral("host"))}, {QStringLiteral("message"), error.message}}));
                break;
            default:
                self->m_problem->setText(core::L(QStringLiteral("publish.hostCouldntCreate"), {{QStringLiteral("host"), host.value(QStringLiteral("host"))}, {QStringLiteral("message"), error.message}}));
                break;
            }
            self->m_problem->show();
            return;
        }
        self->m_progressText->setText(core::L(QStringLiteral("publish.uploadingSnapshotsMore")));
        core::GitOperation *upload = self->m_backend.publishProject(repository.cloneUrl);
        connect(upload, &core::GitOperation::progress, self, [self](int percent, const QString &) {
            if (self)
                self->m_progress->setValue(percent);
        });
        onFinished(self, upload, [self] { self->accept(); },
                   [self](const core::UserFacingError &uploadError) {
                       self->setBusy(false);
                       if (uploadError.isError())
                           ErrorDialog::showError(uploadError, self);
                       // The online project exists and is connected; Sync can finish the upload later.
                       self->accept();
                   });
    });
}

void PublishDialog::setBusy(bool busy, const QString &text)
{
    m_busy = busy;
    m_name->setEnabled(!busy);
    m_description->setEnabled(!busy);
    m_private->setEnabled(!busy);
    m_public->setEnabled(!busy);
    m_where->setEnabled(!busy);
    m_publish->setEnabled(!busy);
    m_cancel->setEnabled(!busy);
    m_progress->setVisible(busy);
    m_progressText->setVisible(busy);
    m_progress->setValue(0);
    m_progressText->setText(text);
    if (busy)
        m_problem->hide();
}

} // namespace gitease::ui
