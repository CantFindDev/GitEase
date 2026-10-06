#include "ui/components/PictureEditor.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace gitease::ui {

PictureEditor::PictureEditor(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_Hover);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void PictureEditor::show(const QString &name, const QString &email, const QPixmap &picture, int side, bool editable)
{
    m_name = name;
    m_email = email;
    m_picture = picture;
    m_editable = editable;
    setFixedSize(side, side);
    setFocusPolicy(editable ? Qt::TabFocus : Qt::NoFocus); // reached with Tab; never focused on opening
    setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    setToolTip(editable ? core::L(QStringLiteral("profile.pictureEdit")) : QString());
    setAccessibleName(core::L(editable ? QStringLiteral("profile.pictureEdit") : QStringLiteral("profile.pictureTitle")));
    setAccessibleDescription(name);
    update();
}

void PictureEditor::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    paintAvatar(painter, QRectF(rect()), m_name, m_email, m_picture);
    if (!m_editable)
        return;
    if (underMouse()) {
        // Darkened inside the picture's shape, with a pencil in the middle.
        QColor shade = themeColor(QStringLiteral("color.bg.base"));
        shade.setAlphaF(Theme::instance().alpha(QStringLiteral("alpha.pictureShade"), 0.8));
        painter.setPen(Qt::NoPen);
        painter.setBrush(shade);
        painter.drawPath(avatarShape(QRectF(rect())));
        const int icon = width() / 3;
        painter.drawPixmap(QPointF((width() - icon) / 2.0, (height() - icon) / 2.0),
                           themeIconPixmap(QStringLiteral("rename"), icon, QStringLiteral("color.text.primary")));
    }
    // Reached with the keyboard (not clicked): the usual focus ring, and Space opens it.
    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
        const qreal ring = Theme::instance().size(QStringLiteral("focusRing"), 2);
        paintFocusRing(painter, QRectF(rect()).adjusted(ring, ring, -ring, -ring), avatarRadius(width()) - ring);
    }
}

void PictureEditor::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_editable && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()) && onEdit)
        onEdit();
}

void PictureEditor::contextMenuEvent(QContextMenuEvent *)
{
    if (m_editable && onEdit)
        onEdit();
}

void PictureEditor::keyPressEvent(QKeyEvent *event)
{
    if (m_editable && onEdit && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)) {
        onEdit();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool PictureEditor::event(QEvent *event)
{
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
        update();
    return QWidget::event(event);
}

} // namespace gitease::ui
