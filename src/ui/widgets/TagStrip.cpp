#include "ui/widgets/TagStrip.h"

#include "core/i18n/Localization.h"
#include "ui/TagLook.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

namespace gitease::ui {

TagStrip::TagStrip(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFont(themeFont(QStringLiteral("sm")));
    setToolTip(core::L(QStringLiteral("tagPicker.buttonHint")));
    setAccessibleName(core::L(QStringLiteral("tagPicker.add")));
}

void TagStrip::setTags(const QList<core::TagDefinition> &tags)
{
    m_tags = tags;
    QStringList names;
    for (const core::TagDefinition &tag : tags)
        names.append(tag.name);
    setAccessibleDescription(names.join(QStringLiteral(", ")));
    updateGeometry();
    update();
}

QSize TagStrip::sizeHint() const
{
    const QSizeF chip = tagChipSize(QStringLiteral("Ag"), font());
    return {200, int(chip.height()) + 4};
}

QSize TagStrip::minimumSizeHint() const
{
    return {int(tagChipSize(QStringLiteral("Ag"), font()).height()) + 4, sizeHint().height()};
}

QRect TagStrip::addButtonRect() const
{
    const int plus = int(tagChipSize(QStringLiteral("Ag"), font()).height());
    int x = 0;
    for (const core::TagDefinition &tag : std::as_const(m_tags)) {
        const int chip = int(std::ceil(tagChipSize(tag.name, font()).width()));
        if (x + chip > width() - plus)
            break;
        x += chip + themeSpace(QStringLiteral("xs"));
    }
    return {x, (height() - plus) / 2, plus, plus};
}

QRect TagStrip::tagsArea() const
{
    const QRect add = addButtonRect();
    return {0, add.top(), add.right() + 1, add.height()};
}

void TagStrip::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QRect add = addButtonRect();
    qreal x = 0;
    for (const core::TagDefinition &tag : std::as_const(m_tags)) {
        const QSizeF size = tagChipSize(tag.name, font());
        if (x + size.width() > add.left())
            break;
        paintTagChip(painter, QRectF(x, add.top(), size.width(), size.height()), tag.name, font(), TagLook::resolve(tag.color));
        x += size.width() + themeSpace(QStringLiteral("xs"));
    }
    paintAddCircle(painter, add, m_overAdd || hasFocus());
}

void TagStrip::mouseMoveEvent(QMouseEvent *event)
{
    const bool over = tagsArea().contains(event->position().toPoint());
    if (over != m_overAdd) {
        m_overAdd = over;
        setCursor(over ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void TagStrip::leaveEvent(QEvent *)
{
    m_overAdd = false;
    update();
}

void TagStrip::mouseReleaseEvent(QMouseEvent *event)
{
    const QRect area = tagsArea();
    if (event->button() == Qt::LeftButton && area.contains(event->position().toPoint()))
        emit pickRequested(QRect(mapToGlobal(area.topLeft()), area.size()));
}

void TagStrip::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        const QRect add = addButtonRect();
        emit pickRequested(QRect(mapToGlobal(add.topLeft()), add.size()));
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace gitease::ui
