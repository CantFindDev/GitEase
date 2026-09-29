#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>

class QVariantAnimation;
class QWidget;

namespace gitease::ui {

// How long things are allowed to move for. The durations live in the theme files (docs/09); this
// decides whether they are used at all, because an animation is optional and the person's own
// setting always wins (docs/07).
namespace Motion {

// Turns every animation off or on. Application sets it from Settings -> Animations and, when that
// says "Same as my computer", from the operating system's own setting. Also switches Qt's own
// menu, combo box and tooltip effects to match.
void setEnabled(bool enabled);
bool enabled();

// The duration for a motion token ("fast", "normal", "slow") in milliseconds, or 0 when animations
// are off -- and 0 means "do it now", never "wait forever".
int duration(const QString &token);

// `from` blended towards `to` by `amount` (0 = from, 1 = to), alpha included.
QColor mix(const QColor &from, const QColor &to, qreal amount);

// Covers `area` with a picture of how it looks right now and fades that picture out, so whatever
// changes underneath next appears to dissolve in. Works over any content (video, 3D, native
// windows), because nothing underneath is touched. Does nothing while animations are off.
void crossFade(QWidget *area, const QString &token = QStringLiteral("normal"));

// Makes a wheel notch glide rather than jump in every scrolling list and panel of the program.
// Touchpads, which already scroll by pixels, are left alone. Installed once, at start-up.
void installSmoothScrolling();

// A value that glides between 0 and 1 and repaints its widget as it goes: the hover fade on a
// button, the slide of a toggle's highlight. With animations off it jumps straight to the end.
class Tween final : public QObject {
    Q_OBJECT
public:
    explicit Tween(QWidget *target, const QString &token = QStringLiteral("fast"));

    // Glides from wherever it is now to `to`.
    void animateTo(qreal to);
    // Goes to `to` at once, stopping any glide.
    void jumpTo(qreal to);
    qreal value() const { return m_value; }
    // Where it is heading (equal to value() once it has arrived).
    qreal target() const { return m_target; }

private:
    QPointer<QWidget> m_widget;
    QVariantAnimation *m_animation;
    QString m_token;
    qreal m_value = 0;
    qreal m_target = 0;
};

} // namespace Motion
} // namespace gitease::ui
