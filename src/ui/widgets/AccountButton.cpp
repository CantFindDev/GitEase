#include "ui/widgets/AccountButton.h"
#include "core/i18n/Localization.h"

#include "ui/dialogs/SignInDialog.h"
#include "ui/online/HostSession.h"
#include "ui/theme/Icons.h"

#include <QDesktopServices>
#include <QMenu>
#include <QMessageBox>
#include <QUrl>

namespace gitease::ui {

AccountButton::AccountButton(HostSession &session, QWidget *parent)
    : QToolButton(parent)
    , m_session(session)
{
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setIconSize(QSize(20, 20));
    setAutoRaise(false);
    connect(this, &QToolButton::clicked, this, [this] {
        if (!m_session.isSignedIn()) {
            SignInDialog dialog(m_session, window());
            dialog.exec();
        }
    });
    connect(&m_session, &HostSession::changed, this, &AccountButton::refresh);
    refresh();
}

void AccountButton::refresh()
{
    if (!m_session.isSignedIn()) {
        setMenu(nullptr);
        setPopupMode(QToolButton::DelayedPopup);
        setIcon(themeIcon(QStringLiteral("github")));
        setText(core::L(QStringLiteral("account.signGithub")));
        setToolTip(core::L(QStringLiteral("account.signPutProjectsOnlineWorkTogether")));
        return;
    }
    const auto &user = m_session.user();
    setText(user.name.isEmpty() ? user.login : user.name);
    setIcon(QIcon(m_session.avatar()));
    setToolTip(core::L(QStringLiteral("account.signedGithubAccount"), {{QStringLiteral("account"), user.login}}));

    auto *menu = new QMenu(this);
    menu->addAction(core::L(QStringLiteral("account.signedAccount"), {{QStringLiteral("account"), user.login}}))->setEnabled(false);
    menu->addAction(core::L(QStringLiteral("account.openMyGithubPage")), this, [this, login = user.login] {
        QDesktopServices::openUrl(m_session.host().profileUrl(login));
    });
    menu->addSeparator();
    menu->addAction(core::L(QStringLiteral("account.signOut")), this, [this] {
        const auto answer = QMessageBox::question(window(), core::L(QStringLiteral("account.signOutQuestion")),
            core::L(QStringLiteral("account.giteaseWontAbleSyncProjectsUntil")),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes)
            m_session.signOut();
    });
    if (QMenu *old = this->menu())
        old->deleteLater();
    setMenu(menu);
    setPopupMode(QToolButton::InstantPopup);
}

} // namespace gitease::ui
