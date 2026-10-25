#pragma once

#include "core/tutorial/PracticeProject.h"
#include "core/tutorial/Tour.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>

class QAction;
class QLineEdit;
class QTimer;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class RepositoryPage;
class TourOverlay;
class TypeOut;

/// Runs the tutorial (docs/07, Tutorial): shows each step over the window, moves on when the person
/// did what it asks (core::Tour), does the step's own part (the pretend teammate's saves, the changes it
/// makes in the practice project) and stops on Finish or a confirmed Skip tutorial. It runs in the
/// practice project, after the introduction on the first launch or from Help.
class TourController final : public QObject {
    Q_OBJECT
public:
    /// The tutorial covers `cover`, the window's content below its title bar and menus.
    TourController(QWidget *cover, core::PracticeProject project, QObject *parent = nullptr);
    ~TourController() override;

    /// Starts at the first step on the practice project shown by `page`.
    void start(RepositoryPage *page, core::IGitBackend *backend);
    /// Takes the tutorial off the window.
    void stop();
    bool isRunning() const { return m_running; }
    /// The step on screen, by its id; empty while not running.
    QString currentStepId() const;
    /// Follows Advanced mode, which the last chapter's step may ask for.
    void setAdvancedMode(bool advanced);

protected:
    /// Keeps the person on the step (the rails): while the tutorial runs, a click, key or menu that isn't
    /// one of the step's controls is held back, in the window and in a dialog or popup the step points into.
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    /// The tutorial ended; `skipped` when the person chose Skip tutorial.
    void stopped(bool skipped);
    /// "Back to the practice project": its tab should come to the front.
    void practiceRequested();

private:
    /// Shows step `index`: brings its section on screen, does its part, and remembers where it started.
    void enter(int index);
    /// The facts now: the practice project's state, the section on screen, the step's controls and the mode.
    core::TourFacts facts() const;
    /// Looks again after anything changed: moves on when the step is done.
    void check();
    /// Points at the step's controls again and puts the bubble beside them; or asks to go back to the practice project.
    void refresh();
    /// Goes to step `index`, or ends at the last.
    void goTo(int index);
    /// Asks whether to skip the whole tutorial, and stops when the person says so.
    void confirmSkip();
    /// Makes the overlay on first use and connects its buttons.
    void makeOverlay();
    /// Where the step's controls are looked for: the page in the practice project, the whole cover otherwise.
    QWidget *searchRoot() const;
    /// The step's controls on screen now, in the window or in a dialog or popup over it.
    QList<QWidget *> currentTargets() const;
    /// The words step `step` asks to be typed, or empty when it takes any.
    QString wantedText(const core::TourStep &step) const;
    /// The step's words, with the words to type (wantedText) in their place.
    QString bodyText(const core::TourStep &step) const;
    /// The step's words are shown: an autoType step starts writing its words into its field.
    void onReady();
    /// Makes the step's locked fields read-only, again if something else (saving) let one go, and gives
    /// back the ones the step no longer holds; `keep` false gives back every one.
    void updateLocks(bool keep = true);
    /// Puts the rails on or takes them off: the event filter and the window's menus.
    void setRails(bool on);

    QWidget *m_cover;
    core::PracticeProject m_project;
    core::Tour m_tour;
    QPointer<TourOverlay> m_overlay; ///< a child of the cover, which may go first when the window closes
    QTimer *m_follow;
    QPointer<RepositoryPage> m_page;
    QPointer<core::IGitBackend> m_backend;
    int m_index = 0;
    core::TourFacts m_start;
    int m_peakChanged = 0;
    int m_clicks = 0; ///< clicks on the step's controls since it started
    bool m_running = false;
    bool m_advanced = false;
    bool m_moving = false; ///< a done step is about to move on
    QList<QWidget *> m_lastTargets;
    bool m_lastElsewhere = false;
    QString m_lastHint;
    QElapsedTimer m_missing; ///< how long the step's dialog or popup has been closed, for returnTo
    bool m_rails = false;
    QList<QPointer<QAction>> m_menus; ///< the window's menus, switched off while the rails are on
    TypeOut *m_fieldTyping; ///< writes an autoType step's words into its field
    /// A field the tutorial holds read-only, and whether it was read-only before.
    struct Lock {
        QPointer<QLineEdit> field;
        bool wasReadOnly = false;
    };
    QList<Lock> m_locks;
};

} // namespace gitease::ui
