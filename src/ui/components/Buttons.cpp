#include "ui/components/Buttons.h"

#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOption>

namespace gitease::ui {
namespace {

// Whether a widget's focus came from the keyboard, which is when a focus ring is drawn.
bool showsFocusRing(const QWidget *widget)
{
    return widget->hasFocus() && widget->window()->testAttribute(Qt::WA_KeyboardFocusChange);
}

// The icon size inside a button.
int buttonIconSize()
{
    return Theme::instance().size(QStringLiteral("icon.sm"), 16);
}

} // namespace

PillButton::PillButton(const QString &text, Variant variant, QWidget *parent)
    : QPushButton(text, parent)
    , m_variant(variant)
    , m_hover(new Motion::Tween(this))
{
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    QFont labelFont = themeFont(QStringLiteral("md"));
    labelFont.setBold(variant == Variant::Primary || variant == Variant::Destructive);
    setFont(labelFont);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void PillButton::setVariant(Variant variant)
{
    if (m_variant == variant)
        return;
    m_variant = variant;
    QFont labelFont = font();
    labelFont.setBold(variant == Variant::Primary || variant == Variant::Destructive);
    setFont(labelFont);
    updateGeometry();
    update();
}

void PillButton::setIconName(const QString &name)
{
    m_iconName = name;
    updateGeometry();
    update();
}

void PillButton::setIconPixels(int pixels)
{
    if (pixels == m_iconSize)
        return;
    m_iconSize = pixels;
    updateGeometry();
    update();
}

QSize PillButton::sizeHint() const
{
    const int padding = themeSpace(QStringLiteral("md"));
    int width = fittingWidth(font(), text()) + 2 * padding;
    if (!m_iconName.isEmpty())
        width += (m_iconSize > 0 ? m_iconSize : buttonIconSize()) + (text().isEmpty() ? 0 : themeSpace(QStringLiteral("sm")));
    const int height = Theme::instance().rowHeight(QStringLiteral("control"), font(), themeSpace(QStringLiteral("xs")));
    if (text().isEmpty() && !m_iconName.isEmpty())
        return {height, height};
    return {width, height};
}

QSize PillButton::minimumSizeHint() const
{
    return sizeHint();
}

void PillButton::setInkToken(const QString &token)
{
    m_ink = token;
    update();
}

QRect PillButton::labelRect() const
{
    return rect();
}

QString PillButton::inkToken() const
{
    if (!isEnabled())
        return QStringLiteral("color.text.disabled");
    if (!m_ink.isEmpty())
        return m_ink;
    switch (m_variant) {
    case Variant::Primary:
        return QStringLiteral("color.text.onAccent");
    case Variant::Danger:
        return QStringLiteral("color.state.deleted");
    case Variant::Destructive:
        return QStringLiteral("color.text.onAccent");
    case Variant::Ghost:
        return underMouse() ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted");
    case Variant::Secondary:
        break;
    }
    return QStringLiteral("color.text.primary");
}

bool PillButton::event(QEvent *event)
{
    // The hover surface fades in and out instead of switching, so moving across a row of
    // buttons feels smooth rather than flickery.
    if (event->type() == QEvent::Enter || event->type() == QEvent::HoverEnter)
        m_hover->animateTo(isEnabled() ? 1.0 : 0.0);
    else if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave)
        m_hover->animateTo(0.0);
    else if (event->type() == QEvent::EnabledChange && !isEnabled())
        m_hover->jumpTo(0.0);
    return QPushButton::event(event);
}

void PillButton::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF area = rect();
    const qreal hover = isEnabled() ? m_hover->value() : 0.0;
    const bool pressed = isDown();
    const bool solid = m_variant == Variant::Primary || m_variant == Variant::Destructive;
    const QString radiusToken = solid ? QStringLiteral("md") : QStringLiteral("sm");
    const qreal radius = theme.radius(radiusToken);

    // The surface.
    if (m_variant == Variant::Primary && isEnabled()) {
        const QColor fill = pressed ? theme.color(QStringLiteral("color.accent.pressed"))
                                    : Motion::mix(theme.color(QStringLiteral("color.accent.base")),
                                                  theme.color(QStringLiteral("color.accent.hover")), hover);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(area, radius, radius);
    } else if (m_variant == Variant::Destructive && isEnabled()) {
        const QColor red = theme.color(QStringLiteral("color.action.danger"));
        const QColor fill = pressed ? red.darker(115) : Motion::mix(red, red.lighter(112), hover);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(area, radius, radius);
    } else if (m_variant == Variant::Ghost) {
        if (hover > 0 || pressed || isChecked()) {
            CardStyle style;
            style.radiusToken = radiusToken;
            style.hovered = !pressed;
            style.selected = pressed || isChecked();
            style.fillToken = QStringLiteral("color.bg.hover");
            painter.save();
            painter.setOpacity(pressed || isChecked() ? 1.0 : hover);
            paintCard(painter, area, style);
            painter.restore();
        }
    } else {
        CardStyle style;
        style.radiusToken = radiusToken;
        style.outlined = true;
        style.fillToken = isEnabled() ? QStringLiteral("color.bg.raised") : QStringLiteral("color.bg.panel");
        if (pressed || isChecked())
            style.fillToken = QStringLiteral("color.bg.selected");
        paintCard(painter, area, style);
        if (!m_ink.isEmpty() && isEnabled()) {
            const qreal rest = theme.alpha(QStringLiteral("alpha.titleButtonRest"), 0.2) / 2;
            QColor tint = theme.color(m_ink);
            tint.setAlphaF(float(rest + rest * hover));
            painter.setPen(Qt::NoPen);
            painter.setBrush(tint);
            painter.drawRoundedRect(area.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
        }
        if (hover > 0 && !pressed && !isChecked()) {
            // The hover surface laid over the resting one, as far as the fade has got.
            style.hovered = true;
            painter.save();
            painter.setOpacity(hover);
            paintCard(painter, area, style);
            painter.restore();
        }
    }

    // The icon and the words, centred together in the label area.
    const QRect label = labelRect();
    const QColor ink = theme.color(inkToken());
    const int iconSize = m_iconName.isEmpty() ? 0 : m_iconSize > 0 ? m_iconSize : buttonIconSize();
    const int gap = m_iconName.isEmpty() || text().isEmpty() ? 0 : themeSpace(QStringLiteral("sm"));
    const int textWidth = std::min(fittingWidth(font(), text()),
                                   label.width() - iconSize - gap - 2 * themeSpace(QStringLiteral("sm")));
    const int left = label.left() + (label.width() - iconSize - gap - textWidth) / 2;
    if (iconSize > 0 && text().isEmpty()) {
        const QPointF middle = QRectF(label).center();
        const QPixmap glyph = Icons::instance().pixmap(m_iconName, iconSize, ink);
        painter.drawPixmap(QRectF(middle.x() - iconSize / 2.0, middle.y() - iconSize / 2.0, iconSize, iconSize), glyph,
                           QRectF(QPointF(), QSizeF(glyph.size())));
    } else if (iconSize > 0) {
        painter.drawPixmap(QRect(left, label.center().y() - iconSize / 2 + 1, iconSize, iconSize),
                           Icons::instance().pixmap(m_iconName, iconSize, ink));
    }
    painter.setPen(ink);
    painter.setFont(font());
    painter.drawText(QRect(left + iconSize + gap, label.top(), textWidth, label.height()),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     fontMetrics().elidedText(text(), Qt::ElideRight, textWidth));

    if (showsFocusRing(this))
        paintFocusRing(painter, area, radius);
}

SplitButton::SplitButton(const QString &text, const QString &menuName, QWidget *parent)
    : PillButton(text, Variant::Primary, parent)
    , m_menu(new QMenu(this))
    , m_menuName(menuName)
{
    setToolTip(QString());
}

QSize SplitButton::sizeHint() const
{
    QSize hint = PillButton::sizeHint();
    hint.rwidth() += Theme::instance().size(QStringLiteral("control"), 28);
    return hint;
}

QRect SplitButton::menuRect() const
{
    const int part = Theme::instance().size(QStringLiteral("control"), 28);
    return QRect(width() - part, 0, part, height());
}

QRect SplitButton::labelRect() const
{
    return rect().adjusted(0, 0, -menuRect().width(), 0);
}

void SplitButton::paintEvent(QPaintEvent *event)
{
    PillButton::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRect part = menuRect();
    // A thin divider in the label colour at low alpha, then the chevron.
    QColor divider = Theme::instance().color(inkToken());
    divider.setAlphaF(0.3f);
    painter.setPen(QPen(divider, 1.0));
    painter.drawLine(QPointF(part.left() + 0.5, part.top() + 6), QPointF(part.left() + 0.5, part.bottom() - 6));
    const int iconSize = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    painter.drawPixmap(QRect(part.center().x() - iconSize / 2 + 1, part.center().y() - iconSize / 2 + 1, iconSize, iconSize),
                       Icons::instance().pixmap(QStringLiteral("chevron-down"), iconSize,
                                                Theme::instance().color(inkToken())));
}

void SplitButton::openMenu()
{
    m_menu->setAccessibleName(m_menuName);
    m_menu->popup(mapToGlobal(QPoint(width() - m_menu->sizeHint().width(), height())));
}

void SplitButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && menuRect().contains(event->position().toPoint())) {
        openMenu();
        return;
    }
    PillButton::mousePressEvent(event);
}

void SplitButton::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Down && event->modifiers().testFlag(Qt::AltModifier)) {
        openMenu();
        return;
    }
    PillButton::keyPressEvent(event);
}

IconButton::IconButton(const QString &iconName, const QString &toolTip, QWidget *parent, bool small)
    : QToolButton(parent)
    , m_iconName(iconName)
    , m_small(small)
    , m_hover(new Motion::Tween(this))
{
    setAttribute(Qt::WA_Hover);
    setToolTip(toolTip);
    setAccessibleName(toolTip);
    setCursor(Qt::PointingHandCursor);
    setAutoRaise(true);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void IconButton::setIconName(const QString &name)
{
    m_iconName = name;
    update();
}

QSize IconButton::sizeHint() const
{
    const int side = Theme::instance().size(m_small ? QStringLiteral("controlSmall") : QStringLiteral("control"),
                                            m_small ? 24 : 28);
    return {side, side};
}

bool IconButton::event(QEvent *event)
{
    // Same fade as the pill buttons.
    if (event->type() == QEvent::Enter || event->type() == QEvent::HoverEnter)
        m_hover->animateTo(isEnabled() ? 1.0 : 0.0);
    else if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave)
        m_hover->animateTo(0.0);
    else if (event->type() == QEvent::EnabledChange && !isEnabled())
        m_hover->jumpTo(0.0);
    return QToolButton::event(event);
}

void IconButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal hover = isEnabled() ? m_hover->value() : 0.0;
    const bool hovered = underMouse() && isEnabled();
    if (hover > 0 || isDown() || isChecked()) {
        CardStyle style;
        style.radiusToken = QStringLiteral("sm");
        style.fillToken = QStringLiteral("color.bg.hover");
        style.hovered = true;
        style.selected = isChecked() || isDown();
        painter.save();
        painter.setOpacity(isChecked() || isDown() ? 1.0 : hover);
        paintCard(painter, rect(), style);
        painter.restore();
    }
    QString ink = QStringLiteral("color.text.muted");
    if (!isEnabled())
        ink = QStringLiteral("color.text.disabled");
    else if (isChecked())
        ink = QStringLiteral("color.accent.text");
    else if (hovered)
        ink = QStringLiteral("color.text.primary");
    const int iconSize = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    painter.drawPixmap(QRect(width() / 2 - iconSize / 2, height() / 2 - iconSize / 2, iconSize, iconSize),
                       Icons::instance().pixmap(m_iconName, iconSize, ink));
    if (showsFocusRing(this))
        paintFocusRing(painter, rect(), Theme::instance().radius(QStringLiteral("sm")));
}

} // namespace gitease::ui
