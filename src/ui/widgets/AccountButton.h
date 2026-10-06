#pragma once

#include <QToolButton>

namespace gitease::ui {

class HostSession;

// "Sign in with GitHub" while signed out; the account (picture + name) with a small menu while signed in.
class AccountButton final : public QToolButton {
    Q_OBJECT
public:
    AccountButton(HostSession &session, QWidget *parent = nullptr);

private:
    void refresh();

    HostSession &m_session;
};

} // namespace gitease::ui
