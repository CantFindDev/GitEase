#include "ui/theme/StudioStyle.h"

#include "ui/theme/Icons.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QPainter>
#include <QLinearGradient>
#include <QComboBox>
#include <QAbstractSpinBox>
#include <QLineEdit>
#include <QPainterPath>
#include <QStyleFactory>
#include <QStyleOption>
#include <QTime>

#include <algorithm>

namespace gitease::ui {
namespace {

// A token colour, read at paint time so a hot reload shows immediately.
QColor token(const char *name)
{
    return Theme::instance().color(QString::fromLatin1(name));
}

// The radius every small control uses (docs/ui/02 §4a).
qreal controlRadius()
{
    return Theme::instance().radius(QStringLiteral("sm"));
}

// Fills and outlines a rounded rectangle, the one shape every repainted control is made of.
void roundedBox(QPainter *painter, const QRectF &rect, qreal radius, const QColor &fill, const QColor &border)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(border.isValid() && border.alpha() > 0 ? QPen(border, 1.0) : QPen(Qt::NoPen));
    painter->setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
    painter->drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    painter->restore();
}

// Whether the control has focus that came from the keyboard, which is when the focus ring shows
// (docs/ui/07: a ring for keyboard focus, none for a mouse click).
bool keyboardFocus(const QStyleOption *option)
{
    return option->state.testFlag(QStyle::State_HasFocus)
        && option->state.testFlag(QStyle::State_KeyboardFocusChange);
}

// The focus ring: drawn just inside the control's rectangle, following its radius.
void focusRing(QPainter *painter, const QRectF &rect, qreal radius)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const qreal width = Theme::instance().size(QStringLiteral("focusRing"), 2);
    painter->setPen(QPen(token("color.focus"), width));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(rect.adjusted(width / 2, width / 2, -width / 2, -width / 2), radius, radius);
    painter->restore();
}

// How long one pass of a busy progress bar's gliding segment takes. A steady loop, not a transition,
// so it is not a motion token.
constexpr int kSweepMs = 1400;

// The thin rounded track a progress bar is drawn as, centred in the space the bar was given.
QRectF progressTrack(const QRect &rect)
{
    const qreal height = 4;
    return QRectF(rect.left(), rect.center().y() - height / 2 + 1, rect.width(), height);
}

// Whether a push button is the dialog's default, which GitEase draws as the primary action.
bool isPrimary(const QStyleOption *option)
{
    const auto *button = qstyleoption_cast<const QStyleOptionButton *>(option);
    return button && button->features.testFlag(QStyleOptionButton::DefaultButton)
        && !button->features.testFlag(QStyleOptionButton::Flat);
}

// The fill of a button-like surface for its state: raised at rest, lighter on hover, the selection
// tone while pressed or checked, and quieter while disabled.
QColor buttonFill(const QStyleOption *option)
{
    const QStyle::State state = option->state;
    if (!state.testFlag(QStyle::State_Enabled))
        return token("color.bg.panel");
    if (state.testFlag(QStyle::State_Sunken) || state.testFlag(QStyle::State_On))
        return token("color.bg.selected");
    if (state.testFlag(QStyle::State_MouseOver))
        return token("color.bg.hover");
    return token("color.bg.raised");
}

} // namespace

StudioStyle::StudioStyle()
    : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion")))
{
}

void StudioStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
                                const QWidget *widget) const
{
    const QRectF rect = option->rect;
    const qreal radius = controlRadius();
    const bool enabled = option->state.testFlag(State_Enabled);

    switch (element) {
    case PE_PanelButtonCommand: {
        const auto *button = qstyleoption_cast<const QStyleOptionButton *>(option);
        const bool flat = button && button->features.testFlag(QStyleOptionButton::Flat);
        if (isPrimary(option) && enabled) {
            QColor fill = token("color.accent.base");
            if (option->state.testFlag(State_Sunken))
                fill = token("color.accent.pressed");
            else if (option->state.testFlag(State_MouseOver))
                fill = token("color.accent.hover");
            roundedBox(painter, rect, Theme::instance().radius(QStringLiteral("md")), fill, QColor());
        } else if (flat) {
            if (option->state & (State_MouseOver | State_Sunken | State_On))
                roundedBox(painter, rect, radius, buttonFill(option), QColor());
        } else {
            roundedBox(painter, rect, radius, buttonFill(option), token("color.line.subtle"));
        }
        if (keyboardFocus(option))
            focusRing(painter, rect, isPrimary(option) ? Theme::instance().radius(QStringLiteral("md")) : radius);
        return;
    }
    case PE_PanelButtonTool: {
        const bool raised = option->state & (State_MouseOver | State_Sunken | State_On);
        if (raised && enabled)
            roundedBox(painter, rect, radius, buttonFill(option), QColor());
        if (keyboardFocus(option))
            focusRing(painter, rect, radius);
        return;
    }
    case PE_FrameButtonTool:
    case PE_FrameDefaultButton:
    case PE_FrameFocusRect:
    case PE_FrameLineEdit:
        // Borders and focus are part of the panels above and below; Fusion's own would double them.
        return;
    case PE_PanelLineEdit: {
        const auto *frame = qstyleoption_cast<const QStyleOptionFrame *>(option);
        // A frameless field sits on whatever surface holds it (the composer's card, a combo box),
        // so it paints nothing of its own; a filled bar there reads as a box inside a box.
        if (frame && frame->lineWidth <= 0)
            return;
        const bool focused = option->state.testFlag(State_HasFocus);
        // A field is a rounded square set into its surface: the input fill, a faint shadow along the
        // inside of its top edge, and the outline (the focus colour while typing).
        const qreal fieldRadius = Theme::instance().radius(QStringLiteral("md"));
        roundedBox(painter, rect, fieldRadius, enabled ? option->palette.color(QPalette::Base) : token("color.bg.panel"), QColor());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QPainterPath inside;
        inside.addRoundedRect(rect.adjusted(1, 1, -1, -1), fieldRadius - 1, fieldRadius - 1);
        painter->setClipPath(inside);
        QLinearGradient shade(rect.topLeft(), rect.topLeft() + QPointF(0, 4));
        shade.setColorAt(0, QColor(0, 0, 0, 70));
        shade.setColorAt(1, QColor(0, 0, 0, 0));
        painter->fillRect(rect, shade);
        painter->restore();
        roundedBox(painter, rect, fieldRadius, QColor(), focused ? token("color.focus") : token("color.line.subtle"));
        return;
    }
    case PE_Frame:
    case PE_FrameGroupBox:
    case PE_FrameMenu:
        roundedBox(painter, rect, Theme::instance().radius(QStringLiteral("md")), QColor(), token("color.line.subtle"));
        return;
    case PE_PanelMenu:
    case PE_PanelTipLabel:
        roundedBox(painter, rect, controlRadius(), token("color.bg.raised"), token("color.line.subtle"));
        return;
    case PE_IndicatorCheckBox: {
        const QRectF box = QRectF(rect).adjusted(1, 1, -1, -1);
        const bool on = option->state.testFlag(State_On);
        const bool partly = option->state.testFlag(State_NoChange);
        if ((on || partly) && enabled)
            roundedBox(painter, box, 3, token("color.accent.base"), QColor());
        else
            roundedBox(painter, box, 3, option->palette.color(QPalette::Base),
                       enabled ? token("color.text.muted") : token("color.text.disabled"));
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(enabled ? token("color.text.onAccent") : token("color.text.disabled"), 1.8,
                             Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (on) {
            QPainterPath tick;
            tick.moveTo(box.left() + box.width() * 0.24, box.top() + box.height() * 0.52);
            tick.lineTo(box.left() + box.width() * 0.43, box.top() + box.height() * 0.70);
            tick.lineTo(box.left() + box.width() * 0.76, box.top() + box.height() * 0.32);
            painter->drawPath(tick);
        } else if (partly) {
            painter->drawLine(QPointF(box.left() + box.width() * 0.28, box.center().y()),
                              QPointF(box.right() - box.width() * 0.28, box.center().y()));
        }
        painter->restore();
        if (keyboardFocus(option))
            focusRing(painter, rect.adjusted(-2, -2, 2, 2), 5);
        return;
    }
    case PE_IndicatorRadioButton: {
        // One of several choices, drawn as a small sliding switch like every on/off control.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRectF track = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = option->state.testFlag(State_On);
        const qreal corner = std::min<qreal>(Theme::instance().radius(QStringLiteral("sm")), track.height() / 3);
        QColor fill = on ? token("color.accent.base") : token("color.bg.hover");
        if (!enabled)
            fill.setAlphaF(0.4f);
        painter->setPen(QPen(token("color.line.subtle"), 1.0));
        painter->setBrush(fill);
        painter->drawRoundedRect(track, corner, corner);
        const qreal knob = track.height() - 4;
        const qreal x = on ? track.right() - 2 - knob : track.left() + 2;
        painter->setPen(Qt::NoPen);
        painter->setBrush(on ? token("color.text.onAccent") : token("color.text.primary"));
        painter->drawRoundedRect(QRectF(x, track.top() + 2, knob, knob), corner - 1, corner - 1);
        painter->restore();
        if (keyboardFocus(option))
            focusRing(painter, rect.adjusted(-2, -2, 2, 2), corner + 2);
        return;
    }
    case PE_IndicatorTabClose: {
        // A quiet cross that brightens on hover, instead of Fusion's red one.
        const bool hovered = option->state.testFlag(State_MouseOver) && enabled;
        if (hovered)
            roundedBox(painter, rect, radius, token("color.bg.hover"), QColor());
        const int side = std::min(option->rect.width(), option->rect.height()) - 4;
        const QPixmap cross = Icons::instance().pixmap(QStringLiteral("close"), side,
                                                       hovered ? token("color.text.primary") : token("color.text.muted"));
        painter->drawPixmap(QRect(option->rect.center().x() - side / 2, option->rect.center().y() - side / 2, side, side), cross);
        return;
    }
    case PE_PanelItemViewItem: {
        // A hovered or selected row gets a soft rounded fill instead of a hard band.
        const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option);
        const bool selected = option->state.testFlag(State_Selected);
        const bool hovered = option->state.testFlag(State_MouseOver) && enabled;
        if (!selected && !hovered) {
            if (item && item->backgroundBrush.style() != Qt::NoBrush)
                painter->fillRect(rect, item->backgroundBrush);
            return;
        }
        painter->fillRect(rect, selected ? token("color.bg.selected") : token("color.bg.hover"));
        return;
    }
    default:
        break;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void StudioStyle::drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                              const QWidget *widget) const
{
    switch (element) {
    case CE_PushButtonLabel:
        if (isPrimary(option) && option->state.testFlag(State_Enabled)) {
            // The label of the primary action sits on the accent, so it takes the accent's text colour.
            QStyleOptionButton copy = *qstyleoption_cast<const QStyleOptionButton *>(option);
            copy.palette.setColor(QPalette::ButtonText, token("color.text.onAccent"));
            QProxyStyle::drawControl(element, &copy, painter, widget);
            return;
        }
        break;
    case CE_TabBarTabLabel:
        if (const auto *tab = qstyleoption_cast<const QStyleOptionTab *>(option); tab && !tab->state.testFlag(State_Selected)) {
            QStyleOptionTab copy = *tab;
            copy.palette.setColor(QPalette::WindowText, token("color.text.muted"));
            copy.palette.setColor(QPalette::ButtonText, token("color.text.muted"));
            QProxyStyle::drawControl(element, &copy, painter, widget);
            return;
        }
        break;
    case CE_TabBarTabShape: {
        // Every tab is outlined on its top and sides; the chosen one is raised with a lighter outline
        // and stays open at the bottom, joined to its page. Hover fills the others.
        const QRectF rect = QRectF(option->rect).adjusted(1.5, 3.5, -1.5, 0);
        const bool selected = option->state.testFlag(State_Selected);
        const bool hovered = option->state.testFlag(State_MouseOver);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        const qreal r = controlRadius() + 2;
        path.addRoundedRect(rect.adjusted(0, 0, 0, r), r, r); // rounded on top only
        painter->setClipRect(rect.adjusted(-1, -1, 1, 0));
        if (selected || hovered)
            painter->fillPath(path, selected ? token("color.bg.raised") : token("color.bg.hover"));
        painter->strokePath(path, QPen(selected ? token("color.line.tabActive") : token("color.line.subtle"), 1));
        painter->restore();
        return;
    }
    case CE_Splitter:
        // Panes are separated by space, not lines (docs/ui/01 principle 1); a hovered handle hints
        // that it can be dragged.
        if (option->state.testFlag(State_MouseOver))
            painter->fillRect(option->rect, token("color.line.subtle"));
        return;
    case CE_MenuBarEmptyArea:
        painter->fillRect(option->rect, token("color.bg.canvas"));
        return;
    case CE_ProgressBarGroove: {
        const QRectF track = progressTrack(option->rect);
        roundedBox(painter, track, track.height() / 2, token("color.bg.hover"), QColor());
        return;
    }
    case CE_ProgressBarContents: {
        const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(option);
        if (!bar)
            break;
        const QRectF track = progressTrack(option->rect);
        const bool busy = bar->minimum == 0 && bar->maximum == 0;
        if (busy) {
            // Fusion's own drawing starts the animation that keeps a busy bar repainting; it is
            // asked to draw into nothing, and the segment below is what is seen.
            painter->save();
            painter->setClipRect(QRect(0, 0, 0, 0));
            QProxyStyle::drawControl(element, option, painter, widget);
            painter->restore();
            // With animations off the segment rests in one place, still saying "working".
            const double phase = Motion::enabled()
                ? double(QTime::currentTime().msecsSinceStartOfDay() % kSweepMs) / kSweepMs
                : 0.35;
            const qreal segment = track.width() * 0.3;
            const qreal left = track.left() - segment + (track.width() + segment) * phase;
            painter->save();
            painter->setClipRect(track);
            roundedBox(painter, QRectF(left, track.top(), segment, track.height()), track.height() / 2,
                       token("color.accent.base"), QColor());
            painter->restore();
            return;
        }
        const qint64 range = qint64(bar->maximum) - bar->minimum;
        const double fraction = range > 0 ? double(qint64(bar->progress) - bar->minimum) / double(range) : 0.0;
        if (fraction > 0) {
            QRectF done = track;
            done.setWidth(std::max(track.height(), track.width() * std::min(1.0, fraction)));
            roundedBox(painter, done, track.height() / 2, token("color.accent.base"), QColor());
        }
        return;
    }
    case CE_ProgressBarLabel:
        return; // the dialogs say in words what is happening; a percentage on the bar is noise
    default:
        break;
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

void StudioStyle::drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
                                     QPainter *painter, const QWidget *widget) const
{
    if (control == CC_ComboBox) {
        const auto *combo = qstyleoption_cast<const QStyleOptionComboBox *>(option);
        if (combo && !combo->editable) {
            // A picker reads as a button with an arrow; the text is drawn by the combo box itself.
            const QRectF rect = option->rect;
            if (combo->frame)
                roundedBox(painter, rect, controlRadius(), buttonFill(option), token("color.line.subtle"));
            QStyleOption arrow = *option;
            arrow.rect = subControlRect(CC_ComboBox, option, SC_ComboBoxArrow, widget);
            arrow.palette.setColor(QPalette::ButtonText, token("color.text.muted"));
            proxy()->drawPrimitive(PE_IndicatorArrowDown, &arrow, painter, widget);
            if (keyboardFocus(option))
                focusRing(painter, rect, controlRadius());
            return;
        }
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

namespace {

/// The room between a text field's edge and its words, on each side.
int fieldPadding()
{
    return Theme::instance().space(QStringLiteral("sm"));
}

/// Whether `widget` is a field of its own with a frame, not the text part of a combo box or spin box.
bool isFramedField(const QWidget *widget)
{
    const auto *field = qobject_cast<const QLineEdit *>(widget);
    return field && field->hasFrame() && !qobject_cast<const QAbstractSpinBox *>(field->parentWidget())
        && !qobject_cast<const QComboBox *>(field->parentWidget());
}

} // namespace

QRect StudioStyle::subElementRect(SubElement element, const QStyleOption *option, const QWidget *widget) const
{
    QRect rect = QProxyStyle::subElementRect(element, option, widget);
    if (element == SE_LineEditContents && isFramedField(widget)) {
        const int extra = std::max(0, fieldPadding() - 3); // Fusion already keeps about 3 px
        rect.adjust(extra, 0, -extra, 0);
    }
    return rect;
}

QSize StudioStyle::sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const
{
    QSize result = QProxyStyle::sizeFromContents(type, option, size, widget);
    if (type == CT_LineEdit && isFramedField(widget)) {
        result.rwidth() += 2 * std::max(0, fieldPadding() - 3);
        result.setHeight(std::max(result.height(), Theme::instance().size(QStringLiteral("control"), 28)));
    }
    return result;
}

int StudioStyle::pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const
{
    switch (metric) {
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical:
        return 0; // a pressed button changes colour; its label does not jump
    case PM_DefaultFrameWidth:
        return 1;
    case PM_MenuBarVMargin:
        // A menu bar that is also the window's title bar is as tall as one (docs/ui/03).
        return themeSpace(QStringLiteral("sm"));
    case PM_SplitterWidth:
        return Theme::instance().size(QStringLiteral("splitterHandle"), 6);
    case PM_MessageBoxIconSize:
        return Theme::instance().size(QStringLiteral("mascot.md"), 64);
    case PM_ExclusiveIndicatorHeight:
        return Theme::instance().size(QStringLiteral("icon.sm"), 16) + 2;
    case PM_ExclusiveIndicatorWidth:
        return 2 * (Theme::instance().size(QStringLiteral("icon.sm"), 16) + 2) - 2;
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

QIcon StudioStyle::standardIcon(StandardPixmap standardIcon, const QStyleOption *option, const QWidget *widget) const
{
    switch (standardIcon) {
    case SP_MessageBoxInformation:
        return QIcon(themeMascot(MascotFace::Calm, QStringLiteral("md")));
    case SP_MessageBoxQuestion:
    case SP_MessageBoxWarning:
        return QIcon(themeMascot(MascotFace::Worried, QStringLiteral("md")));
    case SP_MessageBoxCritical:
        return QIcon(themeMascot(MascotFace::Sad, QStringLiteral("md")));
    default:
        return QProxyStyle::standardIcon(standardIcon, option, widget);
    }
}

int StudioStyle::styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                           QStyleHintReturn *returnData) const
{
    switch (hint) {
    case SH_EtchDisabledText:
    case SH_DitherDisabledText:
        return 0;
    case SH_ToolTipLabel_Opacity:
        return 255;
    default:
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
}

} // namespace gitease::ui
