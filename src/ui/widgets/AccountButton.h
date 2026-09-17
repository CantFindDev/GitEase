#pragma once

#include <QToolButton>

namespace gitease::ui {

class GitHubSession;

// "Sign in with GitHub" while signed out; the account (picture + name) with a small menu while signed in.
class AccountButton final : public QToolButton {
    Q_OBJECT
public:
    AccountButton(GitHubSession &session, QWidget *parent = nullptr);

private:
    void refresh();

    GitHubSession &m_session;
};

} // namespace gitease::ui
