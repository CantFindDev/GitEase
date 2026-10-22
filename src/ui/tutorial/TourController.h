#pragma once

#include "core/tutorial/PracticeProject.h"
#include "core/tutorial/Tour.h"

#include <QObject>
#include <QPointer>

class QTimer;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class RepositoryPage;
class TourOverlay;

/// Runs the tutorial in the practice project (docs/07, Tutorial): shows each step over the window,
/// moves on when the person did what it asks (core::Tour), does the step's own part (the pretend
/// teammate's saves, "Change it for me") and stops on Finish or Skip tutorial.
class TourController final : public QObject {
    Q_OBJECT
public:
    /// The tutorial covers `cover`, the window's content below its title bar and menus.
    TourController(QWidget *cover, core::PracticeProject project, QObject *parent = nullptr);
    ~TourController() override;

    /// Starts at step `index` (0: the beginning) on the practice project shown by `page`.
    void start(RepositoryPage *page, core::IGitBackend *backend, int index = 0);
    /// Takes the tutorial off the window.
    void stop();
    bool isRunning() const { return m_running; }
    /// Follows Advanced mode, which the last chapter's step may ask for.
    void setAdvancedMode(bool advanced);

signals:
    /// The tutorial ended, finished or skipped.
    void stopped();
    /// "Back to the practice project": its tab should come to the front.
    void practiceRequested();

private:
    /// Shows step `index`: brings its section on screen, does its part, and remembers where it started.
    void enter(int index);
    /// The facts now: the practice project's state, the section on screen and the mode.
    core::TourFacts facts() const;
    /// Looks again after anything changed: moves on when the step is done.
    void check();
    /// Points at the step's control again and puts the bubble beside it; or asks to go back to the practice project.
    void refresh();
    /// Goes to step `index`, or ends at the last.
    void goTo(int index);

    QWidget *m_cover;
    core::PracticeProject m_project;
    core::Tour m_tour;
    TourOverlay *m_overlay = nullptr;
    QTimer *m_follow;
    QPointer<RepositoryPage> m_page;
    QPointer<core::IGitBackend> m_backend;
    int m_index = 0;
    core::TourFacts m_start;
    int m_peakChanged = 0;
    bool m_running = false;
    bool m_advanced = false;
    bool m_moving = false; ///< a done step is about to move on
    QList<QWidget *> m_lastTargets;
    bool m_lastElsewhere = false;
};

} // namespace gitease::ui
