#pragma once

#include <QPixmap>
#include <QPointer>
#include <QWidget>

class QHBoxLayout;
class QLabel;
class QPainterPath;
class QVariantAnimation;

namespace gitease::ui {

class PillButton;

/// What the bubble says and offers on one step.
struct TourBubbleText {
    QString place;          ///< "The basics · 2 of 8"
    QString title;
    QString body;           ///< plain text; typed out letter by letter as the step comes
    QString emphasis;       ///< the words in `body` to stand out (the ones to type or pick); empty for none
    QString hint;           ///< said under the body while the person is on the wrong track; empty for none
    QPixmap mascot;         ///< the step's capybara
    bool waiting = false;   ///< the step moves on only once it is done: no Next
    bool lookOnly = false;  ///< the step only shows its controls: they are lit but can't be clicked
    bool last = false;      ///< Next says Finish
    bool elsewhere = false; ///< the practice project isn't on screen: only "Back to the practice project"

    bool operator==(const TourBubbleText &other) const
    {
        return place == other.place && title == other.title && body == other.body && emphasis == other.emphasis && hint == other.hint
               && mascot.cacheKey() == other.mascot.cacheKey() && waiting == other.waiting && lookOnly == other.lookOnly
               && last == other.last && elsewhere == other.elsewhere;
    }
};

/// The tutorial over a window (docs/07, Tutorial): the window dimmed except for the controls a step
/// points at, which stay usable (or only lit, on a step that just shows them), and a bubble with the capybara saying what to do. Clicks outside the
/// controls and the bubble are held back, so the step can't be lost by accident; "Skip tutorial" is
/// always there. A control in a dialog or popup over the window gets its ring there (TourRing), and
/// the bubble keeps clear of the dialog. The overlay is never in a layout and never sizes the window.
/// A new step's words type out (TypeOut; a click on the bubble or a key shows them at once) while the
/// spotlight glides to the step's controls; the controls can be used once the words are shown.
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
    /// Whether the step's words are still typing out.
    bool isTyping() const;
    /// Shows the rest of the step's words at once.
    void finishTyping();
    /// Whether the step's words are all shown, so its controls can be used.
    bool isReady() const { return m_ready; }

signals:
    void nextRequested();
    void skipRequested();
    void practiceRequested();
    /// A control the step points at was clicked.
    void targetClicked();
    /// The step's words are all shown: its controls can be used.
    void ready();

protected:
    void paintEvent(QPaintEvent *event) override;
    /// Takes the rings in dialogs away with the overlay.
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Each target's rectangle in this widget, a little larger; targets not on screen have none.
    QList<QRect> holeRects() const;
    /// The rounded shape cut out of the dimming for `hole`, on the device's pixel grid.
    QPainterPath holeShape(const QRectF &hole) const;
    /// How wide the ring round each hole is (elevation.tour.ringWidth).
    static int ringWidth();
    /// The bubble's words with the first `shown` letters visible: the rest takes its room unseen, so the
    /// bubble keeps its size while they type out.
    QString bodyHtml(qsizetype shown) const;
    /// The step's words are all shown: its controls open and Next shows.
    void becomeReady();
    /// Starts the spotlight's glide from where it is to `holes`.
    void glideTo(const QList<QRectF> &holes);
    /// Lets clicks reach the holes once the spotlight is there and the words are shown; holds them elsewhere.
    void updateMask();
    /// Puts the bubble beside the first hole, or wherever it covers the holes and `keepClear` least.
    void placeBubble(const QList<QRect> &holes, const QList<QRect> &keepClear);
    /// The dialogs and popups open over the window, in this widget's coordinates.
    QList<QRect> openWindows() const;
    /// Rings the targets that sit in a dialog or popup, where this overlay can't draw.
    void ringForeignTargets();

    QList<QPointer<QWidget>> m_targets;
    QList<QPointer<QWidget>> m_rings;
    QList<QRectF> m_holes;     ///< where the spotlight is now, gliding or still
    QList<QRectF> m_fromHoles; ///< where the glide started
    QList<QRectF> m_toHoles;   ///< where the glide ends
    QVariantAnimation *m_glide;
    class TypeOut *m_typing;
    QString m_bodyText;        ///< the step's words, all of them
    QString m_emphasis;
    bool m_ready = true;       ///< the words are all shown
    bool m_nextWanted = false; ///< the step offers Next, once its words are shown
    bool m_glideNext = false;  ///< the next follow() glides to the new step's controls
    QRegion m_mask;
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
