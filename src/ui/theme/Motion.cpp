#include "ui/theme/Motion.h"

#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QGraphicsView>
#include <QHash>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <cmath>

namespace gitease::ui::Motion {
namespace {

// How far one wheel notch moves a list, per line Windows is set to scroll, in pixels.
constexpr int kPixelsPerLine = 20;

bool &enabledFlag()
{
    static bool enabled = true;
    return enabled;
}

// The picture crossFade() lays over an area and fades away.
class FadeOverlay final : public QWidget {
public:
    FadeOverlay(QWidget *area, const QPixmap &picture)
        : QWidget(area)
        , m_picture(picture)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setGeometry(area->rect());
    }

    void setOpacity(qreal opacity)
    {
        m_opacity = opacity;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setOpacity(m_opacity);
        painter.drawPixmap(0, 0, m_picture);
    }

private:
    QPixmap m_picture;
    qreal m_opacity = 1.0;
};

// Turns wheel notches into a short glide of the scroll bar they would have moved.
class SmoothScroller final : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel || !enabledFlag())
            return false;
        auto *area = qobject_cast<QAbstractScrollArea *>(watched->parent());
        if (!area || area->viewport() != watched)
            return false;
        // These scroll by lines or handle the wheel themselves (the graph zooms with it).
        if (qobject_cast<QGraphicsView *>(area) || qobject_cast<QPlainTextEdit *>(area))
            return false;
        const auto *wheel = static_cast<QWheelEvent *>(event);
        // A touchpad already scrolls by pixels, smoothly; and a modifier means something else.
        if (!wheel->pixelDelta().isNull() || wheel->modifiers() != Qt::NoModifier || wheel->angleDelta().y() == 0)
            return false;
        if (auto *view = qobject_cast<QAbstractItemView *>(area);
            view && view->verticalScrollMode() != QAbstractItemView::ScrollPerPixel) {
            view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        }
        QScrollBar *bar = area->verticalScrollBar();
        if (!bar || bar->maximum() <= bar->minimum())
            return false;

        const qreal notches = wheel->angleDelta().y() / 120.0;
        const int distance = int(std::lround(notches * QApplication::wheelScrollLines() * kPixelsPerLine));
        Glide &glide = m_glides[bar];
        const int from = bar->value();
        const bool gliding = glide.animation && glide.animation->state() == QAbstractAnimation::Running;
        const int target = std::clamp((gliding ? glide.target : from) - distance, bar->minimum(), bar->maximum());
        if (target == from && !gliding)
            return false; // at the end: let an outer list scroll instead
        glide.target = target;
        if (!glide.animation) {
            glide.animation = new QVariantAnimation(bar);
            glide.animation->setEasingCurve(QEasingCurve::OutCubic);
            QScrollBar *owner = bar;
            connect(glide.animation, &QVariantAnimation::valueChanged, owner,
                    [owner](const QVariant &value) { owner->setValue(value.toInt()); });
            connect(bar, &QObject::destroyed, this, [this, owner] { m_glides.remove(owner); });
        }
        glide.animation->stop();
        glide.animation->setDuration(std::max(1, duration(QStringLiteral("normal"))));
        glide.animation->setStartValue(from);
        glide.animation->setEndValue(target);
        glide.animation->start();
        return true;
    }

private:
    struct Glide {
        QVariantAnimation *animation = nullptr;
        int target = 0;
    };
    QHash<QScrollBar *, Glide> m_glides;
};

} // namespace

void setEnabled(bool enabled)
{
    enabledFlag() = enabled;
    // Qt's own menus, drop-down lists and tooltips follow the same answer.
    for (const Qt::UIEffect effect : {Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo,
                                      Qt::UI_AnimateTooltip, Qt::UI_FadeTooltip}) {
        QApplication::setEffectEnabled(effect, enabled);
    }
}

bool enabled()
{
    return enabledFlag();
}

int duration(const QString &token)
{
    if (!enabledFlag())
        return 0;
    return Theme::instance().number(QStringLiteral("motion.") + token, 0);
}

QColor mix(const QColor &from, const QColor &to, qreal amount)
{
    const qreal t = std::clamp(amount, 0.0, 1.0);
    const auto blend = [t](float a, float b) { return a + (b - a) * float(t); };
    return QColor::fromRgbF(blend(from.redF(), to.redF()), blend(from.greenF(), to.greenF()),
                            blend(from.blueF(), to.blueF()), blend(from.alphaF(), to.alphaF()));
}

void crossFade(QWidget *area, const QString &token)
{
    const int ms = duration(token);
    if (!area || ms <= 0 || !area->isVisible() || area->width() <= 0 || area->height() <= 0)
        return;
    auto *overlay = new FadeOverlay(area, area->grab());
    overlay->show();
    overlay->raise();
    auto *fade = new QVariantAnimation(overlay);
    fade->setDuration(ms);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);
    fade->setEasingCurve(QEasingCurve::InOutQuad);
    QObject::connect(fade, &QVariantAnimation::valueChanged, overlay,
                     [overlay](const QVariant &value) { overlay->setOpacity(value.toReal()); });
    QObject::connect(fade, &QVariantAnimation::finished, overlay, &QObject::deleteLater);
    fade->start();
}

void installSmoothScrolling()
{
    static SmoothScroller *scroller = nullptr;
    if (scroller || !qApp)
        return;
    scroller = new SmoothScroller(qApp);
    qApp->installEventFilter(scroller);
}

Tween::Tween(QWidget *target, const QString &token)
    : QObject(target)
    , m_widget(target)
    , m_animation(new QVariantAnimation(this))
    , m_token(token)
{
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_value = value.toReal();
        if (m_widget)
            m_widget->update();
    });
}

void Tween::animateTo(qreal to)
{
    if (qFuzzyCompare(to + 1.0, m_target + 1.0) && m_animation->state() == QAbstractAnimation::Running)
        return;
    m_target = to;
    const int ms = duration(m_token);
    if (ms <= 0) {
        jumpTo(to);
        return;
    }
    m_animation->stop();
    m_animation->setDuration(ms);
    m_animation->setStartValue(m_value);
    m_animation->setEndValue(to);
    m_animation->start();
}

void Tween::jumpTo(qreal to)
{
    m_animation->stop();
    m_target = to;
    m_value = to;
    if (m_widget)
        m_widget->update();
}

} // namespace gitease::ui::Motion
