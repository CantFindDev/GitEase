#pragma once

#include <QList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QStackedWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class HostSession;
class PillButton;

/// The introduction (docs/07, Onboarding): a page filling the whole window that walks through
/// welcome, your name, signing in, a short tour and opening a project. Shown on the first start
/// and again from Help → Show the introduction again.
class OnboardingPage final : public QWidget {
    Q_OBJECT
public:
    explicit OnboardingPage(HostSession &session, QWidget *parent = nullptr);

    /// The backend used to read and save the name and email for every project; set once it exists.
    void setBackend(core::IGitBackend *backend) { m_backend = backend; }
    /// Goes back to the first step, for showing the introduction again.
    void restart();

signals:
    /// The person finished or skipped the introduction.
    void finished();
    void openFolderRequested();
    void downloadRequested();
    /// "Try the practice project": the tutorial (docs/07, Tutorial).
    void practiceRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    enum Step { Welcome, Name, SignIn, Tour, Start, StepCount };

    /// A step page: a big title, a sentence or two, and `content` under them, in a column centred
    /// in the page that grows up to `columnWidth` (at scale 1).
    QWidget *makeStep(const QString &title, const QString &body, QWidget *content, int columnWidth);
    QWidget *makeWelcome();
    QWidget *makeName();
    QWidget *makeSignIn();
    QWidget *makeTour();
    QWidget *makeStart();
    void goTo(int step);
    /// Leaves the name step: saves the name and email when both are there and changed.
    void saveName();
    void updateButtons();
    void updateSignIn();
    /// Grows every marked font, the text column and the buttons by `scale` (pageScale); cheap when unchanged.
    void applyScale(double scale);

    HostSession &m_session;
    core::IGitBackend *m_backend = nullptr;
    QStackedWidget *m_steps;
    QList<QLabel *> m_dots;
    PillButton *m_back;
    PillButton *m_next;
    PillButton *m_skip;
    QWidget *m_content;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_email = nullptr;
    QLabel *m_nameProblem = nullptr;
    QString m_savedName;
    QString m_savedEmail;
    QLabel *m_signInState = nullptr;
    PillButton *m_signIn = nullptr;
    double m_scale = 1.0;
    bool m_scaledOnce = false;
};

} // namespace gitease::ui
