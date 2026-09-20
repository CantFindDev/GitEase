#include "ui/dialogs/CloneDialog.h"
#include "core/i18n/Localization.h"

#include "app/settings/AppSettings.h"
#include "core/fs/PathUtils.h"
#include "core/github/GitHub.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/GitHubSession.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

constexpr int kUrlRole = Qt::UserRole + 1;
constexpr int kNameRole = Qt::UserRole + 2;

QString defaultProjectsFolder(const app::AppSettings &settings)
{
    const QString chosen = settings.projectsFolder();
    if (!chosen.isEmpty())
        return chosen;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("GitEase"));
}

} // namespace

CloneDialog::CloneDialog(core::IGitBackend &backend, GitHubSession &session, app::AppSettings &settings, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_session(session)
    , m_settings(settings)
    , m_sources(new QTabWidget(this))
    , m_accountPages(new QStackedWidget(this))
    , m_repositories(new QListWidget(this))
    , m_repositoriesStatus(new QLabel(this))
    , m_url(new QLineEdit(this))
    , m_parentFolder(new QLineEdit(defaultProjectsFolder(settings), this))
    , m_folderName(new QLineEdit(this))
    , m_target(new QLabel(this))
    , m_progress(new QProgressBar(this))
    , m_progressText(new QLabel(this))
    , m_download(new QPushButton(core::L(QStringLiteral("download.download")), this))
    , m_cancel(new QPushButton(core::L(QStringLiteral("download.cancel")), this))
{
    setWindowTitle(core::L(QStringLiteral("download.downloadProject")));

    auto *intro = new QLabel(core::L(QStringLiteral("download.getCopyProjectOnlineExampleOne")), this);
    intro->setWordWrap(true);

    // ---- Source 1: the signed-in account's projects ----
    auto *signedOut = new QWidget(m_accountPages);
    auto *signedOutLayout = new QVBoxLayout(signedOut);
    auto *signInText = new QLabel(core::L(QStringLiteral("download.signGithubSeeProjectsOnesShared")), signedOut);
    signInText->setWordWrap(true);
    auto *signIn = new QPushButton(core::L(QStringLiteral("download.signGithub")), signedOut);
    connect(signIn, &QPushButton::clicked, this, [this] {
        if (SignInDialog::ensureSignedIn(m_session, this))
            loadRepositories();
    });
    signedOutLayout->addWidget(signInText);
    signedOutLayout->addWidget(signIn, 0, Qt::AlignLeft);
    signedOutLayout->addStretch();

    auto *signedIn = new QWidget(m_accountPages);
    auto *signedInLayout = new QVBoxLayout(signedIn);
    signedInLayout->setContentsMargins(0, 0, 0, 0);
    m_repositoriesStatus->setForegroundRole(QPalette::PlaceholderText);
    signedInLayout->addWidget(m_repositoriesStatus);
    signedInLayout->addWidget(m_repositories, 1);
    connect(m_repositories, &QListWidget::currentRowChanged, this, &CloneDialog::updateTarget);
    connect(m_repositories, &QListWidget::itemDoubleClicked, this, &CloneDialog::download);

    m_accountPages->addWidget(signedOut);
    m_accountPages->addWidget(signedIn);

    // ---- Source 2: an address ----
    auto *byAddress = new QWidget(this);
    auto *addressLayout = new QVBoxLayout(byAddress);
    auto *addressText = new QLabel(core::L(QStringLiteral("download.pasteProjectsAddressGithubItsGreen")), byAddress);
    addressText->setWordWrap(true);
    m_url->setPlaceholderText(QStringLiteral("https://github.com/someone/project.git"));
    m_url->setClearButtonEnabled(true);
    connect(m_url, &QLineEdit::textChanged, this, &CloneDialog::updateTarget);
    addressLayout->addWidget(addressText);
    addressLayout->addWidget(m_url);
    addressLayout->addStretch();

    m_sources->addTab(m_accountPages, core::L(QStringLiteral("download.myGithubProjects")));
    m_sources->addTab(byAddress, core::L(QStringLiteral("download.address")));
    connect(m_sources, &QTabWidget::currentChanged, this, &CloneDialog::updateTarget);

    // ---- Where to keep it ----
    auto *browse = new QPushButton(core::L(QStringLiteral("download.chooseMore")), this);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString folder = QFileDialog::getExistingDirectory(this, core::L(QStringLiteral("download.whereShouldDownloadedProjectsGoQuestion")), m_parentFolder->text());
        if (!folder.isEmpty())
            m_parentFolder->setText(folder);
    });
    connect(m_parentFolder, &QLineEdit::textChanged, this, &CloneDialog::updateTarget);
    connect(m_folderName, &QLineEdit::textEdited, this, &CloneDialog::updateTarget);
    auto *parentRow = new QHBoxLayout;
    parentRow->addWidget(m_parentFolder, 1);
    parentRow->addWidget(browse);
    auto *form = new QFormLayout;
    form->addRow(core::L(QStringLiteral("download.save")), parentRow);
    form->addRow(core::L(QStringLiteral("download.folderName")), m_folderName);
    m_target->setWordWrap(true);
    m_target->setForegroundRole(QPalette::PlaceholderText);

    m_progress->setRange(0, 100);
    m_progress->hide();
    m_progressText->hide();

    m_download->setDefault(true);
    connect(m_download, &QPushButton::clicked, this, &CloneDialog::download);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (m_running)
            m_running->cancel();
        else
            reject();
    });
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_download);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_sources, 1);
    layout->addLayout(form);
    layout->addWidget(m_target);
    layout->addWidget(m_progress);
    layout->addWidget(m_progressText);
    layout->addLayout(buttons);
    resize(640, 560);

    connect(&m_session, &GitHubSession::changed, this, &CloneDialog::loadRepositories);
    loadRepositories();
    if (!m_session.isSignedIn())
        m_sources->setCurrentIndex(1);
    updateTarget();
}

QString CloneDialog::folderNameFromUrl(const QString &url)
{
    QString name = url.trimmed();
    while (name.endsWith(QLatin1Char('/')))
        name.chop(1);
    name = name.section(QRegularExpression(QStringLiteral("[/:\\\\]")), -1);
    if (name.endsWith(QLatin1StringView(".git"), Qt::CaseInsensitive))
        name.chop(4);
    return name;
}

void CloneDialog::loadRepositories()
{
    m_accountPages->setCurrentIndex(m_session.isSignedIn() ? 1 : 0);
    m_repositories->clear();
    if (!m_session.isSignedIn())
        return;
    const std::optional<QString> token = m_session.token();
    if (!token) {
        m_repositoriesStatus->setText(core::L(QStringLiteral("download.couldntReadSignTrySigningOut")));
        return;
    }
    m_repositoriesStatus->setText(core::L(QStringLiteral("download.loadingProjectsMore")));
    QPointer<CloneDialog> self(this);
    core::GitHubApi(m_session.http(), *token).listRepositories(this, [self](const QList<core::GitHubRepository> &repositories,
                                                                            const core::GitHubError &error) {
        if (!self)
            return;
        if (error.isError()) {
            self->m_repositoriesStatus->setText(error.kind == core::GitHubError::Kind::Offline
                                                    ? core::L(QStringLiteral("download.giteaseCouldntReachGithubCheckInternet"))
                                                    : core::L(QStringLiteral("download.githubDidntSendProjectsMessage"), {{QStringLiteral("message"), error.message}}));
            return;
        }
        self->m_repositoriesStatus->setText(repositories.isEmpty() ? core::L(QStringLiteral("download.dontHaveAnyProjectsGithubYet"))
                                                                   : core::L(QStringLiteral("download.pickProject")));
        for (const core::GitHubRepository &repository : repositories) {
            QString text = repository.fullName;
            text += repository.isPrivate ? core::L(QStringLiteral("download.private")) : core::L(QStringLiteral("download.public"));
            if (!repository.description.isEmpty())
                text += QLatin1Char('\n') + repository.description;
            auto *item = new QListWidgetItem(text, self->m_repositories);
            item->setData(kUrlRole, repository.cloneUrl);
            item->setData(kNameRole, repository.name);
        }
        if (!repositories.isEmpty())
            self->m_repositories->setCurrentRow(0);
    });
}

QString CloneDialog::chosenUrl() const
{
    if (m_sources->currentIndex() == 1)
        return m_url->text().trimmed();
    const QListWidgetItem *item = m_repositories->currentItem();
    return item && m_session.isSignedIn() ? item->data(kUrlRole).toString() : QString();
}

QString CloneDialog::targetFolder() const
{
    const QString name = m_folderName->text().trimmed();
    if (name.isEmpty() || m_parentFolder->text().trimmed().isEmpty())
        return {};
    return QDir::cleanPath(QDir(m_parentFolder->text().trimmed()).filePath(name));
}

void CloneDialog::updateTarget()
{
    if (!m_folderName->isModified()) {
        const QListWidgetItem *item = m_repositories->currentItem();
        m_folderName->setText(m_sources->currentIndex() == 0 && item ? item->data(kNameRole).toString()
                                                                     : folderNameFromUrl(m_url->text()));
    }
    const QString target = targetFolder();
    const bool exists = !target.isEmpty() && QDir(target).exists() && !QDir(target).isEmpty();
    m_target->setText(target.isEmpty() ? QString()
                      : exists ? core::L(QStringLiteral("download.fileAlreadyExistsIsntEmptyChoose"), {{QStringLiteral("file"), core::PathUtils::displayPath(target)}})
                               : core::L(QStringLiteral("download.savedFile"), {{QStringLiteral("file"), core::PathUtils::displayPath(target)}}));
    m_download->setEnabled(!m_running && !chosenUrl().isEmpty() && !target.isEmpty() && !exists);
}

void CloneDialog::download()
{
    const QString url = chosenUrl();
    const QString target = targetFolder();
    if (url.isEmpty() || target.isEmpty() || m_running)
        return;
    m_settings.setProjectsFolder(m_parentFolder->text().trimmed());
    const bool existedBefore = QDir(target).exists();
    m_running = m_backend.cloneProject(url, target);
    setBusy(true);
    m_progressText->setText(core::L(QStringLiteral("download.startingDownloadMore")));
    connect(m_running, &core::GitOperation::progress, this, [this](int percent, const QString &phase) {
        m_progress->setValue(percent);
        m_progressText->setText(phase.isEmpty() ? core::L(QStringLiteral("download.downloadingMore")) : core::L(QStringLiteral("download.downloadingPhase"), {{QStringLiteral("phase"), phase}}));
    });
    onFinished(this, m_running,
        [this, target] {
            m_running = nullptr;
            m_downloaded = target;
            accept();
        },
        [this, target, existedBefore](const core::UserFacingError &error) {
            m_running = nullptr;
            // A stopped or failed download leaves a half-filled folder that only this download created.
            if (!existedBefore)
                QDir(target).removeRecursively();
            setBusy(false);
            if (error.isError())
                ErrorDialog::showError(error, this);
        });
}

void CloneDialog::setBusy(bool busy)
{
    m_sources->setEnabled(!busy);
    m_parentFolder->setEnabled(!busy);
    m_folderName->setEnabled(!busy);
    m_progress->setVisible(busy);
    m_progressText->setVisible(busy);
    m_progress->setValue(0);
    m_cancel->setText(busy ? core::L(QStringLiteral("download.stopDownload")) : core::L(QStringLiteral("download.cancel")));
    updateTarget();
}

} // namespace gitease::ui
