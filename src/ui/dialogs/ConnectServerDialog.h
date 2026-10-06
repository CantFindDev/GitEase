#pragma once

#include "core/host/Host.h"

#include <QDialog>

#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QComboBox;
class QFormLayout;
class QDialogButtonBox;
class QWidget;

namespace gitease::ui {

/// "Connect a server" (docs/08): a server of its own, never github.com or gitlab.com (those have their
/// own rows): a team's GitLab or GitHub Enterprise Server (its address and, optionally, GitEase's
/// application id there), or any other Git server (Gitea, Forgejo, Bitbucket Server…), signed in to
/// with a user name and password. Gives the host to sign in to; the sign-in
/// itself is SignInDialog's.
class ConnectServerDialog final : public QDialog {
    Q_OBJECT
public:
    /// `isConnected` answers whether the profile already has a host, so it isn't added twice;
    /// `suggested` is a server of its own to offer filled in (a project's host), or empty;
    /// `gitLabOnly` offers only a GitLab of its own (a GitLab profile).
    ConnectServerDialog(std::function<bool(const QString &hostId)> isConnected, QWidget *parent = nullptr,
                        const QUrl &suggested = {}, bool gitLabOnly = false);

    /// Asks, and gives the host chosen, or nothing when the person cancelled.
    static std::optional<core::Host> ask(std::function<bool(const QString &hostId)> isConnected, QWidget *parent,
                                         const QUrl &suggested = {}, bool gitLabOnly = false);

    core::Host host() const;

private:
    /// Shows the application id only for a GitLab or GitHub of its own, and
    /// says what is wrong with the address, if anything.
    void update();

    std::function<bool(const QString &)> m_isConnected;
    QComboBox *m_kind;     ///< own GitLab, GitHub Enterprise Server, or another Git server
    QLabel *m_kindHint;    ///< one line on the kind chosen
    QLineEdit *m_address;
    QLineEdit *m_appId;
    QFormLayout *m_form;
    bool m_appIdShown = true; ///< whether the application id row was showing when the window last fitted itself
    QLabel *m_problem;
    QLabel *m_httpWarning; ///< an http address: the password isn't encrypted on the way
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
