#include "ui/components/Paint.h"

#include "ui/components/AvatarPictures.h"

#include "core/model/People.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace gitease::ui {

void paintCard(QPainter &painter, const QRectF &rect, const CardStyle &style)
{
    const Theme &theme = Theme::instance();
    const qreal radius = theme.radius(style.radiusToken);
    QColor fill = theme.color(style.fillToken);
    if (style.selected)
        fill = theme.color(QStringLiteral("color.bg.selected"));
    else if (style.hoverAmount >= 0)
        fill = Motion::mix(fill, theme.color(style.hoverToken), style.hoverAmount);
    else if (style.hovered)
        fill = theme.color(style.hoverToken);
    if (style.arrival > 0 && !style.selected)
        fill = Motion::mix(fill, theme.color(QStringLiteral("color.bg.selected")), style.arrival);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    if (style.selected)
        painter.setPen(QPen(theme.color(QStringLiteral("color.line.selected")), 1.0));
    else if (style.outlined)
        painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
    else
        painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    painter.restore();
}

int fittingWidth(const QFont &font, const QString &text)
{
    return int(std::ceil(QFontMetricsF(font).horizontalAdvance(text))) + 1;
}

void paintFocusRing(QPainter &painter, const QRectF &rect, qreal radius)
{
    const Theme &theme = Theme::instance();
    const qreal width = theme.size(QStringLiteral("focusRing"), 2);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme.color(QStringLiteral("color.focus")), width));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(rect.adjusted(width / 2, width / 2, -width / 2, -width / 2), radius, radius);
    painter.restore();
}

QString stateIconName(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return QStringLiteral("file-new");
    case core::ChangeKind::Modified:
        return QStringLiteral("file-edited");
    case core::ChangeKind::Deleted:
        return QStringLiteral("file-deleted");
    case core::ChangeKind::Renamed:
        return QStringLiteral("file-renamed");
    case core::ChangeKind::Conflicted:
        return QStringLiteral("conflict");
    case core::ChangeKind::LeftOut:
        return QStringLiteral("eye-off");
    }
    return QStringLiteral("file");
}

QString stateColorToken(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return QStringLiteral("color.state.added");
    case core::ChangeKind::Modified:
        return QStringLiteral("color.state.modified");
    case core::ChangeKind::Deleted:
        return QStringLiteral("color.state.deleted");
    case core::ChangeKind::Renamed:
        return QStringLiteral("color.state.renamed");
    case core::ChangeKind::Conflicted:
        return QStringLiteral("color.state.conflict");
    case core::ChangeKind::LeftOut:
        return QStringLiteral("color.state.other");
    }
    return QStringLiteral("color.state.other");
}

void paintStatusGlyph(QPainter &painter, const QRectF &rect, core::ChangeKind kind)
{
    const int size = int(std::min(rect.width(), rect.height()));
    const QRectF target(rect.center().x() - size / 2.0, rect.center().y() - size / 2.0, size, size);
    if (kind != core::ChangeKind::LeftOut) {
        paintChangeBadge(painter, target.adjusted(1, 1, -1, -1), kind);
        return;
    }
    const QPixmap glyph = Icons::instance().pixmap(stateIconName(kind), size, stateColorToken(kind));
    painter.drawPixmap(target.toRect(), glyph);
}

QSizeF chipSize(const QString &text, const QFont &font, ChipStyle style)
{
    const QFontMetricsF metrics(font);
    const qreal padding = themeSpace(QStringLiteral("sm"));
    const qreal height = std::max<qreal>(18, metrics.height() + 4);
    qreal width = metrics.horizontalAdvance(text) + 2 * padding;
    if (style == ChipStyle::Version)
        width += height / 2; // the dot and its gap
    return {width, height};
}

void paintNodeGlyph(QPainter &painter, const QPointF &centre, qreal node, const QColor &color, const QColor &hollowFill,
                    bool hollow, bool ringed)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath diamond;
    diamond.moveTo(centre.x(), centre.y() - node / 2 - 1);
    diamond.lineTo(centre.x() + node / 2 + 1, centre.y());
    diamond.lineTo(centre.x(), centre.y() + node / 2 + 1);
    diamond.lineTo(centre.x() - node / 2 - 1, centre.y());
    diamond.closeSubpath();
    painter.setPen(QPen(color, 1.5));
    painter.setBrush(hollow ? hollowFill : color);
    painter.drawPath(diamond);
    if (ringed) {
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(centre, node, node);
    }
    painter.restore();
}

void paintChip(QPainter &painter, const QRectF &rect, const QString &text, const QFont &font,
               ChipStyle style, const QColor &dot)
{
    const Theme &theme = Theme::instance();
    const QSizeF size = chipSize(text, font, style);
    const QRectF chip(rect.topLeft(), size);
    const qreal padding = themeSpace(QStringLiteral("sm"));

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (style == ChipStyle::Strong) {
        painter.setPen(QPen(theme.color(QStringLiteral("color.accent.text")), 1));
        painter.setBrush(theme.color(QStringLiteral("color.accent.base")));
        painter.drawRoundedRect(chip.adjusted(0.5, 0.5, -0.5, -0.5), chip.height() / 2, chip.height() / 2);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.color(style == ChipStyle::Accent ? QStringLiteral("color.bg.selected")
                                                                : QStringLiteral("color.bg.hover")));
        painter.drawRoundedRect(chip, chip.height() / 2, chip.height() / 2);
    }

    qreal textLeft = chip.left() + padding;
    if (style == ChipStyle::Version) {
        const qreal radius = chip.height() * 0.2;
        painter.setBrush(dot.isValid() ? dot : theme.color(QStringLiteral("color.text.muted")));
        painter.drawEllipse(QPointF(textLeft + radius, chip.center().y()), radius, radius);
        textLeft += chip.height() / 2;
    }
    painter.setFont(font);
    painter.setPen(theme.color(style == ChipStyle::Strong   ? QStringLiteral("color.text.onAccent")
                               : style == ChipStyle::Accent ? QStringLiteral("color.accent.text")
                                                            : QStringLiteral("color.text.muted")));
    painter.drawText(QRectF(textLeft, chip.top(), chip.right() - textLeft, chip.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, text);
    painter.restore();
}

QSizeF tagChipSize(const QString &text, const QFont &font)
{
    return chipSize(text, font, ChipStyle::Neutral);
}

void paintTagChip(QPainter &painter, const QRectF &rect, const QString &text, const QFont &font, const QColor &color)
{
    const Theme &theme = Theme::instance();
    const QRectF chip(rect.topLeft(), tagChipSize(text, font));
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    QColor wash = color;
    wash.setAlphaF(float(theme.alpha(QStringLiteral("alpha.noticeFill"), 0.18)));
    painter.setPen(Qt::NoPen);
    painter.setBrush(wash);
    const qreal radius = theme.radius(QStringLiteral("sm"));
    painter.drawRoundedRect(chip, radius, radius);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(chip, Qt::AlignCenter, text);
    painter.restore();
}

void paintChangeBadge(QPainter &painter, const QRectF &rect, core::ChangeKind kind)
{
    QString state = QStringLiteral("modified");
    QString glyph = QStringLiteral("mark-edited");
    switch (kind) {
    case core::ChangeKind::New:
        state = QStringLiteral("added");
        glyph = QStringLiteral("mark-new");
        break;
    case core::ChangeKind::Deleted:
        state = QStringLiteral("deleted");
        glyph = QStringLiteral("mark-deleted");
        break;
    case core::ChangeKind::Renamed:
        state = QStringLiteral("renamed");
        glyph = QStringLiteral("mark-renamed");
        break;
    case core::ChangeKind::Conflicted:
        state = QStringLiteral("conflict");
        glyph = QStringLiteral("warning");
        break;
    case core::ChangeKind::Modified:
    case core::ChangeKind::LeftOut:
        break;
    }
    const Theme &theme = Theme::instance();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme.color(QStringLiteral("color.state.") + state));
    const qreal radius = std::min<qreal>(theme.radius(QStringLiteral("sm")), rect.width() / 4);
    painter.drawRoundedRect(rect, radius, radius);
    const qreal inset = rect.width() * 0.18;
    const QRectF glyphRect = rect.adjusted(inset, inset, -inset, -inset);
    const qreal ratio = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
    QPixmap mark = Icons::instance().pixmap(glyph, int(std::ceil(glyphRect.width() * ratio)), QStringLiteral("color.state.markInk"));
    painter.drawPixmap(glyphRect, mark, QRectF(mark.rect()));
    painter.restore();
}

void paintAddCircle(QPainter &painter, const QRectF &rect, bool hovered)
{
    const Theme &theme = Theme::instance();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor ink = theme.color(hovered ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted"));
    const qreal side = std::min({rect.width(), rect.height(), qreal(theme.size(QStringLiteral("glyph"), 12))});
    const QRectF circle(rect.center().x() - side / 2, rect.center().y() - side / 2, side, side);
    painter.setPen(QPen(ink, 1.0));
    painter.setBrush(hovered ? theme.color(QStringLiteral("color.bg.hover")) : Qt::transparent);
    painter.drawEllipse(circle.adjusted(0.5, 0.5, -0.5, -0.5));
    const qreal arm = side * 0.25;
    painter.setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(circle.center().x() - arm, circle.center().y()), QPointF(circle.center().x() + arm, circle.center().y()));
    painter.drawLine(QPointF(circle.center().x(), circle.center().y() - arm), QPointF(circle.center().x(), circle.center().y() + arm));
    painter.restore();
}

qreal avatarRadius(qreal side)
{
    // A size token holds whole pixels, so the roundness is read as a plain number.
    return side * Theme::instance().alpha(QStringLiteral("size.avatar.roundness"), 0.28);
}

QPainterPath avatarShape(const QRectF &square)
{
    QPainterPath shape;
    const qreal radius = avatarRadius(std::min(square.width(), square.height()));
    shape.addRoundedRect(square, radius, radius);
    return shape;
}

void paintAvatar(QPainter &painter, const QRectF &rect, const QString &name, const QString &email)
{
    paintAvatar(painter, rect, name, email, AvatarPictures::instance().forEmail(email));
}

void paintAvatar(QPainter &painter, const QRectF &rect, const QString &name, const QString &email, const QPixmap &picture)
{
    const Theme &theme = Theme::instance();
    const qreal side = std::min(rect.width(), rect.height());
    const QRectF square(rect.center().x() - side / 2, rect.center().y() - side / 2, side, side);
    const int index = core::People::avatarIndex(email, name, theme.avatarColorCount());

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (!picture.isNull()) {
        painter.setClipPath(avatarShape(square), Qt::IntersectClip);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        // A moving picture (a GIF) shows its current frame.
        const QPixmap frame = AvatarPictures::instance().frameFor(picture, painter, square);
        painter.drawPixmap(square, frame, QRectF(frame.rect()));
        painter.restore();
        return;
    }
    painter.setBrush(theme.avatarColor(index));
    painter.drawPath(avatarShape(square));

    QFont font = themeFont(QStringLiteral("sm"));
    font.setBold(true);
    font.setPixelSize(std::max(7, int(side * 0.4)));
    painter.setFont(font);
    painter.setPen(theme.color(QStringLiteral("color.onAvatar")));
    painter.drawText(square, Qt::AlignCenter, core::People::initials(name, email));
    painter.restore();
}

int raisedPanelMargin()
{
    return std::max(4, Theme::instance().number(QStringLiteral("elevation.popup.shadowBlur"), 16) / 2);
}

void paintRaisedPanel(QPainter &painter, const QRectF &rect, int margin)
{
    const Theme &theme = Theme::instance();
    painter.setRenderHint(QPainter::Antialiasing);

    const qreal radius = theme.radius(QStringLiteral("lg"));
    const QRectF body = rect.adjusted(margin, margin, -margin, -margin);

    // A soft shadow built from a few widening, fading outlines: cheaper than a graphics effect, and
    // safe over a video or 3D viewer, which an effect on this widget would slow down or blank.
    const double alpha = theme.alpha(QStringLiteral("elevation.popup.shadowAlpha"), 0.35);
    const int offsetY = theme.number(QStringLiteral("elevation.popup.shadowOffsetY"), 4);
    const QColor shadowBase = theme.color(QStringLiteral("color.bg.canvas")).darker(300);
    for (int i = margin; i > 0; --i) {
        QColor shade = shadowBase;
        shade.setAlphaF(float(alpha * (1.0 - double(i) / margin) / 3.0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(shade);
        painter.drawRoundedRect(body.adjusted(-i, -i + offsetY, i, i + offsetY), radius + i, radius + i);
    }

    QPainterPath path;
    path.addRoundedRect(body, radius, radius);
    painter.fillPath(path, theme.color(QStringLiteral("color.bg.raised")));
    painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
    painter.drawPath(path);
}

} // namespace gitease::ui
