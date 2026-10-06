#pragma once

#include <QDialog>
#include <QUrl>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

namespace gitease::core {
class DeviceFlow;
struct HostAccount;
struct HostToken;
}

namespace gitease::ui {

class HostSession;

// "Sign in with GitHub" (or a GitLab) in three plain steps: explain → show the code to enter on the
// host's site → done. A GitLab server with no GitEase application takes a pasted access token
// instead. Also points people without an account to the host's free sign-up.
class SignInDialog final : public QDialog {
    Q_OBJECT
public:
    SignInDialog(HostSession &session, QWidget *parent = nullptr);

    // Shows the dialog if not signed in yet. Returns true when signed in afterwards.
    static bool ensureSignedIn(HostSession &session, QWidget *parent, const QString &reason = {});

    void setReason(const QString &reason);
    /// Signs in for a profile that isn't the active one (or one being made): the account goes to
    /// `connected` instead of becoming this session's.
    void connectForOtherProfile(std::function<void(const core::HostAccount &user)> connected) { m_otherProfile = std::move(connected); }

private:
    void start();
    void showCode(const QString &code, const QUrl &url);
    void showProblem(const QString &text);
    /// Checks and keeps `token` (from the code or pasted), then shows the last page.
    void finishSignIn(const core::HostToken &token);

    HostSession &m_session;
    core::DeviceFlow *m_flow;
    QStackedWidget *m_pages;
    QLabel *m_reason;
    QLabel *m_code;
    QLabel *m_waiting;
    QLabel *m_problem;
    QLabel *m_done;
    QPushButton *m_openGitHub;
    QLineEdit *m_tokenField;
    QLineEdit *m_userField; ///< the user name on a plain Git server
    QUrl m_verificationUrl;
    std::function<void(const core::HostAccount &)> m_otherProfile;
};

} // namespace gitease::ui
