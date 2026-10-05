#pragma once

#include <QDialog>
#include <QUrl>

#include <functional>

class QLabel;
class QPushButton;
class QStackedWidget;

namespace gitease::core {
class DeviceFlow;
struct GitHubUser;
}

namespace gitease::ui {

class GitHubSession;

// "Sign in with GitHub" in three plain steps: explain → show the code to enter on github.com → done.
// Also points people without an account to GitHub's free sign-up.
class SignInDialog final : public QDialog {
    Q_OBJECT
public:
    SignInDialog(GitHubSession &session, QWidget *parent = nullptr);

    // Shows the dialog if not signed in yet. Returns true when signed in afterwards.
    static bool ensureSignedIn(GitHubSession &session, QWidget *parent, const QString &reason = {});

    void setReason(const QString &reason);
    /// Signs in for a profile that isn't the active one (or one being made): the account goes to
    /// `connected` instead of becoming this session's.
    void connectForOtherProfile(std::function<void(const core::GitHubUser &user)> connected) { m_otherProfile = std::move(connected); }

private:
    void start();
    void showCode(const QString &code, const QUrl &url);
    void showProblem(const QString &text);

    GitHubSession &m_session;
    core::DeviceFlow *m_flow;
    QStackedWidget *m_pages;
    QLabel *m_reason;
    QLabel *m_code;
    QLabel *m_waiting;
    QLabel *m_problem;
    QLabel *m_done;
    QPushButton *m_openGitHub;
    QUrl m_verificationUrl;
    std::function<void(const core::GitHubUser &)> m_otherProfile;
};

} // namespace gitease::ui
