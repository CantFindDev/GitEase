#include "ui/components/PopupPanel.h"

#include "ui/components/Inputs.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace gitease::ui {

PopupPanel::PopupPanel(QWidget *parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , m_outer(new QVBoxLayout(this))
    , m_content(new QVBoxLayout)
    , m_footer(new QVBoxLayout)
{
    setAttribute(Qt::WA_TranslucentBackground);
    const int margin = shadowMargin();
    const int padding = themeSpace(QStringLiteral("sm"));
    m_outer->setContentsMargins(margin + padding, margin + padding, margin + padding, margin + padding);
    m_outer->setSpacing(themeSpace(QStringLiteral("sm")));
    m_content->setContentsMargins(0, 0, 0, 0);
    m_footer->setContentsMargins(0, themeSpace(QStringLiteral("xs")), 0, 0);
    m_footer->setSpacing(0);
    m_outer->addLayout(m_content, 1);
    m_outer->addLayout(m_footer);
}

int PopupPanel::shadowMargin() const
{
    return std::max(4, Theme::instance().number(QStringLiteral("elevation.popup.shadowBlur"), 16) / 2);
}

SearchField *PopupPanel::addSearch(const QString &placeholder)
{
    if (!m_search) {
        m_search = new SearchField(placeholder, this);
        m_outer->insertWidget(0, m_search);
    }
    return m_search;
}

void PopupPanel::popup(QWidget *anchor, int width)
{
    popupAt(anchor, QRect(anchor->mapToGlobal(QPoint(0, 0)), anchor->size()), width > 0 ? width : anchor->width());
}

void PopupPanel::popupAt(QWidget *owner, const QRect &globalAnchor, int width)
{
    m_anchor = owner;
    const int margin = shadowMargin();
    const int wanted = width + 2 * margin;
    adjustSize();
    resize(wanted, sizeHint().height());

    // Just under the anchor, lined up with its left edge, and kept on the screen.
    QPoint where(globalAnchor.left() - margin, globalAnchor.bottom() + 1 - margin + 4);
    if (const QScreen *screen = owner->screen()) {
        const QRect room = screen->availableGeometry();
        const int maxHeight = int(room.height() * 0.6);
        if (height() > maxHeight)
            resize(this->width(), maxHeight);
        where.setX(std::clamp(where.x(), room.left(), room.right() - this->width()));
        if (where.y() + height() > room.bottom())
            where.setY(globalAnchor.top() - height() + margin);
    }
    // Opens with a short fade and a small drop towards its place, like a menu, not a pop.
    const int ms = Motion::duration(QStringLiteral("fast"));
    if (ms > 0) {
        const int drop = themeSpace(QStringLiteral("xs"));
        setWindowOpacity(0.0);
        move(where - QPoint(0, drop));
        show();
        auto *fade = new QVariantAnimation(this);
        fade->setDuration(ms);
        fade->setStartValue(0.0);
        fade->setEndValue(1.0);
        fade->setEasingCurve(QEasingCurve::OutCubic);
        connect(fade, &QVariantAnimation::valueChanged, this, [this, where, drop](const QVariant &value) {
            const qreal t = value.toReal();
            setWindowOpacity(t);
            move(where - QPoint(0, int(std::lround(drop * (1.0 - t)))));
        });
        fade->start(QAbstractAnimation::DeleteWhenStopped);
    } else {
        setWindowOpacity(1.0);
        move(where);
        show();
    }
    if (m_search)
        m_search->setFocus(Qt::PopupFocusReason);
    else
        focusNextChild();
}

void PopupPanel::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    // Esc returns to the control that opened the popup, never to somewhere unexpected.
    if (m_anchor)
        m_anchor->setFocus(Qt::PopupFocusReason);
}

void PopupPanel::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int margin = shadowMargin();
    const qreal radius = theme.radius(QStringLiteral("md"));
    const QRectF body = QRectF(rect()).adjusted(margin, margin, -margin, -margin);

    const double alpha = theme.alpha(QStringLiteral("elevation.popup.shadowAlpha"), 0.35);
    const int offsetY = theme.number(QStringLiteral("elevation.popup.shadowOffsetY"), 4);
    const QColor shadowBase = theme.color(QStringLiteral("color.bg.canvas")).darker(300);
    painter.setPen(Qt::NoPen);
    for (int i = margin; i > 0; --i) {
        QColor shade = shadowBase;
        shade.setAlphaF(float(alpha * (1.0 - double(i) / margin) / 3.0));
        painter.setBrush(shade);
        painter.drawRoundedRect(body.adjusted(-i, -i + offsetY, i, i + offsetY), radius + i, radius + i);
    }
    QPainterPath path;
    path.addRoundedRect(body, radius, radius);
    painter.fillPath(path, theme.color(QStringLiteral("color.bg.raised")));
    painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
    painter.drawPath(path);
    if (m_footer->count() > 0) {
        const qreal y = m_footer->geometry().top() + 0.5;
        painter.drawLine(QPointF(body.left() + 1, y), QPointF(body.right() - 1, y));
    }
}

} // namespace gitease::ui
