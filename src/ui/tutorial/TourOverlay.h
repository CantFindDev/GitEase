#pragma once

#include <QPointer>
#include <QWidget>

class QHBoxLayout;
class QLabel;
class QPainterPath;

namespace gitease::ui {

class PillButton;

/// What the bubble says and offers on one step.
struct TourBubbleText {
    QString place;          ///< "The basics · 2 of 8"
    QString title;
    QString body;
    bool waiting = false;   ///< the step moves on only once it is done: no Next
    bool first = false;     ///< no Back
    bool last = false;      ///< Next says Finish
    bool offersChange = false;
    QStringList chapters;   ///< chapter names to start from, on the first step only
    bool elsewhere = false; ///< the practice project isn't on screen: only "Back to the practice project"
};

/// The tutorial over a window (docs/07, Tutorial): the window dimmed except for one control, which
/// stays usable, and a bubble with the capybara saying what to do. Clicks outside the control and the
/// bubble are held back, so the step can't be lost by accident; "Skip tutorial" is always there.
class TourOverlay final : public QWidget {
    Q_OBJECT
public:
    /// Covers `window` (a top-level window) and follows its size.
    explicit TourOverlay(QWidget *window);

    /// Points at `targets` (none: the whole window dims) and says `text`.
    void show(const QList<QWidget *> &targets, const TourBubbleText &text);
    /// Moves the hole and the bubble after the target or the window moved; cheap when nothing did.
    void follow();

signals:
    void nextRequested();
    void backRequested();
    void skipChapterRequested();
    void skipRequested();
    void changeRequested();
    void chapterChosen(int index);
    void practiceRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Each target's rectangle in this widget, a little larger; targets not on screen have none.
    QList<QRect> holeRects() const;
    /// The rounded shape cut out of the dimming for `hole`.
    static QPainterPath holeShape(const QRect &hole);
    /// How wide the ring round each hole is.
    static int ringWidth();
    /// Puts the bubble beside the first hole, or wherever it covers the holes least.
    void placeBubble(const QList<QRect> &holes);

    QList<QPointer<QWidget>> m_targets;
    QList<QRect> m_holes;
    QRect m_bubbleRect;
    bool m_elsewhere = false; ///< only the bubble shows, nothing dims
    QWidget *m_bubble;
    QLabel *m_place;
    QLabel *m_title;
    QLabel *m_body;
    QLabel *m_waiting;
    QWidget *m_chapters;
    PillButton *m_change;
    PillButton *m_skip;
    PillButton *m_skipChapter;
    PillButton *m_back;
    PillButton *m_next;
    PillButton *m_practice;
};

} // namespace gitease::ui
