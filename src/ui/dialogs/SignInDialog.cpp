#include "ui/dialogs/SignInDialog.h"
#include "core/i18n/Localization.h"

#include "core/github/DeviceFlow.h"
#include "ui/online/HostSession.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

QLabel *heading(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    QFont font = themeFont(QStringLiteral("title"));
    font.setBold(true);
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

SignInDialog::SignInDialog(HostSession &session, QWidget *parent)
    : QDialog(parent)
    , m_session(session)
    , m_flow(new core::DeviceFlow(session.http(), session.host(), this))
    , m_pages(new QStackedWidget(this))
    , m_reason(new QLabel(this))
    , m_code(new QLabel(this))
    , m_waiting(new QLabel(this))
    , m_problem(new QLabel(this))
    , m_done(new QLabel(this))
    , m_openGitHub(new QPushButton(core::L(QStringLiteral("signIn.openHost"), {{QStringLiteral("host"), session.host().displayName()}}), this))
    , m_tokenField(new QLineEdit(this))
    , m_userField(new QLineEdit(this))
{
    const bool plainServer = session.host().kind() == core::HostKind::GitServer;
    const QVariantMap host{{QStringLiteral("host"), m_session.host().displayName()}};
    setWindowTitle(core::L(QStringLiteral("signIn.signInWithHost"), host));

    // ---- 1. Why and how ----
    auto *intro = new QWidget(m_pages);
    auto *introLayout = new QVBoxLayout(intro);
    introLayout->addWidget(heading(core::L(QStringLiteral("signIn.signInWithHost"), host), intro));
    m_reason->setWordWrap(true);
    m_reason->hide();
    introLayout->addWidget(m_reason);
    introLayout->addWidget(paragraph(core::L(QStringLiteral("signIn.whyHost"), host), intro));
    introLayout->addSpacing(12);
    auto *startButton = new QPushButton(core::L(QStringLiteral("signIn.signInWithHost"), host), intro);
    startButton->setDefault(true);
    startButton->setMinimumHeight(startButton->sizeHint().height() * 3 / 2);
    connect(startButton, &QPushButton::clicked, this, &SignInDialog::start);
    introLayout->addWidget(startButton);
    introLayout->addSpacing(12);
    if (const QUrl signUpUrl = m_session.host().signUpUrl(); signUpUrl.isValid()) {
        auto *signUp = new QLabel(core::L(QStringLiteral("signIn.noAccountYet"),
                                          {{QStringLiteral("host"), m_session.host().displayName()}, {QStringLiteral("address"), signUpUrl.toString()}}),
                                  intro);
        signUp->setOpenExternalLinks(true);
        signUp->setWordWrap(true);
        introLayout->addWidget(signUp);
    }
    introLayout->addStretch();

    // ---- 2. The code ----
    auto *codePage = new QWidget(m_pages);
    auto *codeLayout = new QVBoxLayout(codePage);
    codeLayout->addWidget(heading(core::L(QStringLiteral("signIn.enterCodeOnHost"), host), codePage));
    codeLayout->addWidget(paragraph(core::L(QStringLiteral("signIn.copyCodeGiteaseAlreadyCopied")), codePage));
    QFont codeFont = themeMonoFont(QStringLiteral("display"));
    codeFont.setBold(true);
    m_code->setFont(codeFont);
    m_code->setAlignment(Qt::AlignCenter);
    m_code->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *copy = new QPushButton(core::L(QStringLiteral("signIn.copyCode")), codePage);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_code->text()); });
    auto *codeRow = new QHBoxLayout;
    codeRow->addStretch();
    codeRow->addWidget(m_code);
    codeRow->addSpacing(12);
    codeRow->addWidget(copy);
    codeRow->addStretch();
    codeLayout->addLayout(codeRow);
    codeLayout->addSpacing(8);
    codeLayout->addWidget(paragraph(core::L(QStringLiteral("signIn.openHostPasteCode"), host), codePage));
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
    problemLayout->addWidget(heading(core::L(QStringLiteral("signIn.signDidntFinish")), problemPage));
    m_problem->setWordWrap(true);
    problemLayout->addWidget(m_problem);
    auto *retry = new QPushButton(core::L(QStringLiteral("signIn.tryAgain")), problemPage);
    connect(retry, &QPushButton::clicked, this, &SignInDialog::start);
    problemLayout->addWidget(retry, 0, Qt::AlignLeft);
    problemLayout->addStretch();

    // ---- 3b. Done ----
    auto *donePage = new QWidget(m_pages);
    auto *doneLayout = new QVBoxLayout(donePage);
    doneLayout->addWidget(heading(core::L(QStringLiteral("signIn.youreSigned")), donePage));
    m_done->setWordWrap(true);
    doneLayout->addWidget(m_done);
    auto *close = new QPushButton(core::L(QStringLiteral("signIn.continue")), donePage);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    doneLayout->addWidget(close, 0, Qt::AlignLeft);
    doneLayout->addStretch();

    // ---- 2b. An access token, on a GitLab server with no GitEase application ----
    // ---- (or a user name and password, on a plain Git server) ----
    auto *tokenPage = new QWidget(m_pages);
    auto *tokenLayout = new QVBoxLayout(tokenPage);
    tokenLayout->addWidget(heading(core::L(plainServer ? QStringLiteral("signIn.serverTitle") : QStringLiteral("signIn.tokenTitle"), host), tokenPage));
    tokenLayout->addWidget(paragraph(core::L(plainServer ? QStringLiteral("signIn.serverIntro") : QStringLiteral("signIn.tokenIntro"), host), tokenPage));
    auto *openTokenPage = new QPushButton(core::L(plainServer ? QStringLiteral("signIn.openServer") : QStringLiteral("signIn.openTokenPage"), host), tokenPage);
    connect(openTokenPage, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(m_session.host().accessTokenPage()); });
    tokenLayout->addWidget(openTokenPage, 0, Qt::AlignLeft);
    m_userField->setParent(tokenPage);
    m_userField->setPlaceholderText(core::L(QStringLiteral("signIn.userPlaceholder")));
    m_userField->setVisible(plainServer);
    m_userField->setAccessibleName(core::L(QStringLiteral("signIn.userPlaceholder")));
    m_tokenField->setAccessibleName(core::L(plainServer ? QStringLiteral("signIn.passwordPlaceholder") : QStringLiteral("signIn.tokenPlaceholder")));
    tokenLayout->addWidget(m_userField);
    m_tokenField->setParent(tokenPage);
    m_tokenField->setEchoMode(QLineEdit::Password);
    m_tokenField->setPlaceholderText(core::L(plainServer ? QStringLiteral("signIn.passwordPlaceholder") : QStringLiteral("signIn.tokenPlaceholder")));
    tokenLayout->addWidget(m_tokenField);
    auto *useToken = new QPushButton(core::L(QStringLiteral("signIn.tokenSignIn")), tokenPage);
    useToken->setDefault(true);
    useToken->setEnabled(false);
    const auto canSignIn = [this, useToken, plainServer] {
        useToken->setEnabled(!m_tokenField->text().trimmed().isEmpty() && (!plainServer || !m_userField->text().trimmed().isEmpty()));
    };
    connect(m_tokenField, &QLineEdit::textChanged, useToken, canSignIn);
    connect(m_userField, &QLineEdit::textChanged, useToken, canSignIn);
    connect(useToken, &QPushButton::clicked, this, [this] {
        core::HostToken token;
        token.access = m_tokenField->text().trimmed();
        token.user = m_userField->text().trimmed();
        m_tokenField->clear();
        finishSignIn(token);
    });
    tokenLayout->addWidget(useToken, 0, Qt::AlignLeft);
    tokenLayout->addStretch();

    m_pages->addWidget(intro);
    m_pages->addWidget(codePage);
    m_pages->addWidget(problemPage);
    m_pages->addWidget(donePage);
    m_pages->addWidget(tokenPage);
    if (plainServer)
        m_pages->setCurrentWidget(tokenPage); // nothing to explain first: there is no website step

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
            showProblem(core::L(QStringLiteral("session.couldntReachHost"), {{QStringLiteral("host"), m_session.host().displayName()}}));
            break;
        case core::DeviceFlow::Failure::Denied:
            showProblem(core::L(QStringLiteral("signIn.cancelledOnHost"), {{QStringLiteral("host"), m_session.host().displayName()}}));
            break;
        case core::DeviceFlow::Failure::Expired:
            showProblem(core::L(QStringLiteral("signIn.codeExpiredBeforeEnteredTryAgain")));
            break;
        case core::DeviceFlow::Failure::Other:
            showProblem(core::L(QStringLiteral("signIn.hostDidntAllowRightNow"), {{QStringLiteral("host"), m_session.host().displayName()}}));
            break;
        }
    });
    connect(m_flow, &core::DeviceFlow::succeeded, this, &SignInDialog::finishSignIn);
    connect(this, &QDialog::finished, m_flow, &core::DeviceFlow::cancel);
}

bool SignInDialog::ensureSignedIn(HostSession &session, QWidget *parent, const QString &reason)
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
    if (!m_session.host().hasDeviceSignIn()) {
        m_pages->setCurrentIndex(4); // the access token page
        m_tokenField->setFocus();
        return;
    }
    m_code->setText(QStringLiteral("…"));
    m_waiting->setText(core::L(QStringLiteral("signIn.askingHostCode"), {{QStringLiteral("host"), m_session.host().displayName()}}));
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
    m_waiting->setText(core::L(QStringLiteral("signIn.waitingApproveOnHost"), {{QStringLiteral("host"), m_session.host().displayName()}}));
}

void SignInDialog::finishSignIn(const core::HostToken &token)
{
    m_waiting->setText(core::L(QStringLiteral("signIn.approvedFinishingMore")));
    if (m_otherProfile) {
        m_session.connectForOtherProfile(token, [this](const core::HostAccount &user, const QString &problem) {
            if (!problem.isEmpty()) {
                showProblem(problem);
                return;
            }
            m_otherProfile(user);
            m_done->setText(core::L(QStringLiteral("profiles.connectedForProfile"), {{QStringLiteral("account"), user.login}}));
            m_pages->setCurrentIndex(3);
        });
        return;
    }
    m_session.completeSignIn(token, [this](const QString &problem) {
        if (!problem.isEmpty()) {
            showProblem(problem);
            return;
        }
        m_done->setText(core::L(QStringLiteral("signIn.signedInToHost"),
                                {{QStringLiteral("host"), m_session.host().displayName()}, {QStringLiteral("account"), m_session.user().login}}));
        m_pages->setCurrentIndex(3);
    });
}

void SignInDialog::showProblem(const QString &text)
{
    m_problem->setText(text);
    m_pages->setCurrentIndex(2);
}

} // namespace gitease::ui
