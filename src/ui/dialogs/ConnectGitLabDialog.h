#pragma once

#include "core/host/Host.h"

#include <QDialog>

#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QRadioButton;
class QDialogButtonBox;

namespace gitease::ui {

/// "Connect GitLab": gitlab.com, or the address of a team's own GitLab server with, optionally,
/// GitEase's application id there (docs/08). Gives the host to sign in to; the sign-in itself is
/// SignInDialog's.
class ConnectGitLabDialog final : public QDialog {
    Q_OBJECT
public:
    /// `isConnected` answers whether the profile already has a host, so it isn't added twice.
    ConnectGitLabDialog(std::function<bool(const QString &hostId)> isConnected, QWidget *parent = nullptr);

    /// Asks, and gives the host chosen, or nothing when the person cancelled.
    static std::optional<core::Host> ask(std::function<bool(const QString &hostId)> isConnected, QWidget *parent);

    core::Host host() const;

private:
    /// Greys the server fields for gitlab.com and says what is wrong with the address, if anything.
    void update();

    std::function<bool(const QString &)> m_isConnected;
    QRadioButton *m_gitLabCom;
    QRadioButton *m_ownServer;
    QLineEdit *m_address;
    QLineEdit *m_appId;
    QLabel *m_problem;
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
