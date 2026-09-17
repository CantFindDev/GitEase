#include "ui/dialogs/SignInDialog.h"

#include "core/github/DeviceFlow.h"
#include "core/github/GitHub.h"
#include "ui/online/GitHubSession.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

QLabel *heading(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    QFont font = label->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.35);
    label->setFont(font);
    label->setWordWrap(true);
    return label;
}

QLabel *paragraph(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    return label;
}

} // namespace

SignInDialog::SignInDialog(GitHubSession &session, QWidget *parent)
    : QDialog(parent)
    , m_session(session)
    , m_flow(new core::DeviceFlow(session.http(), QString::fromLatin1(core::GitHub::kClientId),
                                  QString::fromLatin1(core::GitHub::kScopes), this))
    , m_pages(new QStackedWidget(this))
    , m_reason(new QLabel(this))
    , m_code(new QLabel(this))
    , m_waiting(new QLabel(this))
    , m_problem(new QLabel(this))
    , m_done(new QLabel(this))
    , m_openGitHub(new QPushButton(tr("2.  Open GitHub"), this))
{
    setWindowTitle(tr("Sign in with GitHub"));

    // ---- 1. Why and how ----
    auto *intro = new QWidget(m_pages);
    auto *introLayout = new QVBoxLayout(intro);
    introLayout->addWidget(heading(tr("Sign in with GitHub"), intro));
    m_reason->setWordWrap(true);
    m_reason->hide();
    introLayout->addWidget(m_reason);
    introLayout->addWidget(paragraph(
        tr("GitHub is where your projects are kept online, so you can share them with your team and never lose them.\n\n"
           "You'll sign in on GitHub's own website. GitEase never sees your password; GitHub gives it a key that is "
           "stored safely in your computer's password storage."), intro));
    introLayout->addSpacing(12);
    auto *startButton = new QPushButton(tr("Sign in with GitHub"), intro);
    startButton->setDefault(true);
    startButton->setMinimumHeight(startButton->sizeHint().height() * 3 / 2);
    connect(startButton, &QPushButton::clicked, this, &SignInDialog::start);
    introLayout->addWidget(startButton);
    introLayout->addSpacing(12);
    auto *signUp = new QLabel(tr("No GitHub account yet? <a href=\"%1\">Create one for free</a>, then come back and sign in.")
                                  .arg(QString::fromLatin1(core::GitHub::kSignUpUrl)), intro);
    signUp->setOpenExternalLinks(true);
    signUp->setWordWrap(true);
    introLayout->addWidget(signUp);
    introLayout->addStretch();

    // ---- 2. The code ----
    auto *codePage = new QWidget(m_pages);
    auto *codeLayout = new QVBoxLayout(codePage);
    codeLayout->addWidget(heading(tr("Enter this code on GitHub"), codePage));
    codeLayout->addWidget(paragraph(tr("1.  Copy the code (GitEase already copied it for you)."), codePage));
    QFont codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    codeFont.setPointSizeF(codeFont.pointSizeF() * 2.6);
    codeFont.setBold(true);
    m_code->setFont(codeFont);
    m_code->setAlignment(Qt::AlignCenter);
    m_code->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *copy = new QPushButton(tr("Copy code"), codePage);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_code->text()); });
    auto *codeRow = new QHBoxLayout;
    codeRow->addStretch();
    codeRow->addWidget(m_code);
    codeRow->addSpacing(12);
    codeRow->addWidget(copy);
    codeRow->addStretch();
    codeLayout->addLayout(codeRow);
    codeLayout->addSpacing(8);
    codeLayout->addWidget(paragraph(tr("2.  Open GitHub in your browser, paste the code and click \"Authorize GitEase\"."), codePage));
    m_openGitHub->setDefault(true);
    m_openGitHub->setMinimumHeight(m_openGitHub->sizeHint().height() * 3 / 2);
    connect(m_openGitHub, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(m_verificationUrl); });
    codeLayout->addWidget(m_openGitHub);
    codeLayout->addSpacing(8);
    m_waiting->setWordWrap(true);
    m_waiting->setForegroundRole(QPalette::PlaceholderText);
    codeLayout->addWidget(m_waiting);
    codeLayout->addStretch();

    // ---- 3a. Problem ----
    auto *problemPage = new QWidget(m_pages);
    auto *problemLayout = new QVBoxLayout(problemPage);
    problemLayout->addWidget(heading(tr("Sign-in didn't finish"), problemPage));
    m_problem->setWordWrap(true);
    problemLayout->addWidget(m_problem);
    auto *retry = new QPushButton(tr("Try again"), problemPage);
    connect(retry, &QPushButton::clicked, this, &SignInDialog::start);
    problemLayout->addWidget(retry, 0, Qt::AlignLeft);
    problemLayout->addStretch();

    // ---- 3b. Done ----
    auto *donePage = new QWidget(m_pages);
    auto *doneLayout = new QVBoxLayout(donePage);
    doneLayout->addWidget(heading(tr("You're signed in"), donePage));
    m_done->setWordWrap(true);
    doneLayout->addWidget(m_done);
    auto *close = new QPushButton(tr("Continue"), donePage);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    doneLayout->addWidget(close, 0, Qt::AlignLeft);
    doneLayout->addStretch();

    m_pages->addWidget(intro);
    m_pages->addWidget(codePage);
    m_pages->addWidget(problemPage);
    m_pages->addWidget(donePage);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_pages, 1);
    layout->addWidget(buttons);
    setMinimumSize(520, 400);

    connect(m_flow, &core::DeviceFlow::codeReady, this, &SignInDialog::showCode);
    connect(m_flow, &core::DeviceFlow::failed, this, [this](core::DeviceFlow::Failure failure, const QString &) {
        switch (failure) {
        case core::DeviceFlow::Failure::Offline:
            showProblem(tr("GitEase couldn't reach GitHub. Check your internet connection and try again."));
            break;
        case core::DeviceFlow::Failure::Denied:
            showProblem(tr("The sign-in was cancelled on GitHub. If that was a mistake, just try again."));
            break;
        case core::DeviceFlow::Failure::Expired:
            showProblem(tr("The code expired before it was entered. Try again to get a new code."));
            break;
        case core::DeviceFlow::Failure::Other:
            showProblem(tr("GitHub didn't allow the sign-in right now. Please try again in a moment."));
            break;
        }
    });
    connect(m_flow, &core::DeviceFlow::succeeded, this, [this](const QString &token) {
        m_waiting->setText(tr("Approved! Finishing…"));
        m_session.completeSignIn(token, [this](const QString &problem) {
            if (!problem.isEmpty()) {
                showProblem(problem);
                return;
            }
            m_done->setText(tr("Signed in to GitHub as %1. GitEase can now put your projects online and get your "
                               "team's changes.").arg(m_session.user().login));
            m_pages->setCurrentIndex(3);
        });
    });
    connect(this, &QDialog::finished, m_flow, &core::DeviceFlow::cancel);
}

bool SignInDialog::ensureSignedIn(GitHubSession &session, QWidget *parent, const QString &reason)
{
    if (session.isSignedIn())
        return true;
    SignInDialog dialog(session, parent);
    dialog.setReason(reason);
    dialog.exec();
    return session.isSignedIn();
}

void SignInDialog::setReason(const QString &reason)
{
    m_reason->setText(reason);
    m_reason->setVisible(!reason.isEmpty());
}

void SignInDialog::start()
{
    m_code->setText(QStringLiteral("…"));
    m_waiting->setText(tr("Asking GitHub for a code…"));
    m_openGitHub->setEnabled(false);
    m_pages->setCurrentIndex(1);
    m_flow->start();
}

void SignInDialog::showCode(const QString &code, const QUrl &url)
{
    m_code->setText(code);
    m_verificationUrl = url;
    m_openGitHub->setEnabled(true);
    QApplication::clipboard()->setText(code);
    m_waiting->setText(tr("Waiting for you to approve on GitHub… This window continues by itself."));
}

void SignInDialog::showProblem(const QString &text)
{
    m_problem->setText(text);
    m_pages->setCurrentIndex(2);
}

} // namespace gitease::ui
