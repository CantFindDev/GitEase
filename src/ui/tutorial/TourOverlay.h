#pragma once

#include <QPixmap>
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
    QString hint;           ///< said under the body while the person is on the wrong track; empty for none
    QPixmap mascot;         ///< the step's capybara
    bool waiting = false;   ///< the step moves on only once it is done: no Next
    bool lookOnly = false;  ///< the step only shows its controls: they are lit but can't be clicked
    bool last = false;      ///< Next says Finish
    bool elsewhere = false; ///< the practice project isn't on screen: only "Back to the practice project"

    bool operator==(const TourBubbleText &other) const
    {
        return place == other.place && title == other.title && body == other.body && hint == other.hint
               && mascot.cacheKey() == other.mascot.cacheKey() && waiting == other.waiting && lookOnly == other.lookOnly
               && last == other.last && elsewhere == other.elsewhere;
    }
};

/// The tutorial over a window (docs/07, Tutorial): the window dimmed except for the controls a step
/// points at, which stay usable (or only lit, on a step that just shows them), and a bubble with the capybara saying what to do. Clicks outside the
/// controls and the bubble are held back, so the step can't be lost by accident; "Skip tutorial" is
/// always there. A control in a dialog or popup over the window gets its ring there (TourRing), and
/// the bubble keeps clear of the dialog. The overlay is never in a layout and never sizes the window.
class TourOverlay final : public QWidget {
    Q_OBJECT
public:
    /// Covers `window` (a top-level window) and follows its size.
    explicit TourOverlay(QWidget *window);
    ~TourOverlay() override;

    /// Points at `targets` (none: the whole window dims) and says `text`.
    void show(const QList<QWidget *> &targets, const TourBubbleText &text);
    /// Moves the hole and the bubble after the target or the window moved; cheap when nothing did.
    void follow();

signals:
    void nextRequested();
    void skipRequested();
    void practiceRequested();
    /// A control the step points at was clicked.
    void targetClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    /// Takes the rings in dialogs away with the overlay.
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Each target's rectangle in this widget, a little larger; targets not on screen have none.
    QList<QRect> holeRects() const;
    /// The rounded shape cut out of the dimming for `hole`.
    static QPainterPath holeShape(const QRect &hole);
    /// How wide the ring round each hole is.
    static int ringWidth();
    /// Puts the bubble beside the first hole, or wherever it covers the holes and `keepClear` least.
    void placeBubble(const QList<QRect> &holes, const QList<QRect> &keepClear);
    /// The dialogs and popups open over the window, in this widget's coordinates.
    QList<QRect> openWindows() const;
    /// Rings the targets that sit in a dialog or popup, where this overlay can't draw.
    void ringForeignTargets();

    QList<QPointer<QWidget>> m_targets;
    QList<QPointer<QWidget>> m_rings;
    QList<QRect> m_holes;
    QRect m_bubbleRect;
    bool m_elsewhere = false; ///< only the bubble shows, nothing dims
    bool m_lookOnly = false;  ///< the holes are lit but hold clicks back like the dimming
    bool m_followQueued = false;
    QWidget *m_bubble;
    QLabel *m_place;
    QLabel *m_title;
    QLabel *m_body;
    QLabel *m_hint;
    QLabel *m_waiting;
    QLabel *m_mascot;
    PillButton *m_skip;
    PillButton *m_next;
    PillButton *m_practice;
};

} // namespace gitease::ui
