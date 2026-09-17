#include "ui/widgets/AccountButton.h"

#include "ui/dialogs/SignInDialog.h"
#include "ui/online/GitHubSession.h"

#include <QDesktopServices>
#include <QMenu>
#include <QMessageBox>
#include <QUrl>

namespace gitease::ui {

AccountButton::AccountButton(GitHubSession &session, QWidget *parent)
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
    connect(&m_session, &GitHubSession::changed, this, &AccountButton::refresh);
    refresh();
}

void AccountButton::refresh()
{
    if (!m_session.isSignedIn()) {
        setMenu(nullptr);
        setPopupMode(QToolButton::DelayedPopup);
        setIcon({});
        setText(tr("Sign in with GitHub"));
        setToolTip(tr("Sign in to put projects online and work together with your team."));
        return;
    }
    const auto &user = m_session.user();
    setText(user.name.isEmpty() ? user.login : user.name);
    setIcon(QIcon(m_session.avatar()));
    setToolTip(tr("Signed in to GitHub as %1").arg(user.login));

    auto *menu = new QMenu(this);
    menu->addAction(tr("Signed in as %1").arg(user.login))->setEnabled(false);
    menu->addAction(tr("Open my GitHub page"), this, [login = user.login] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/%1").arg(login)));
    });
    menu->addSeparator();
    menu->addAction(tr("Sign out"), this, [this] {
        const auto answer = QMessageBox::question(window(), tr("Sign out?"),
            tr("GitEase won't be able to sync your projects until you sign in again. Your files stay as they are."),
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
