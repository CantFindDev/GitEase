#include "ui/widgets/FileVersionDelegate.h"

#include "core/model/FileChange.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QPainter>
#include <QPainterPath>

namespace gitease::ui {
namespace {

/// Row heights, in logical pixels: a person's row and a version's card with its gap.
constexpr int kPersonHeight = 30;
constexpr int kCardHeight = 58;
/// The change mark's side, and the width of the column it sits in.
constexpr int kMarkSide = 16;
constexpr int kGutter = 34;

/// The kind of row at `row` of `index`'s model, or Person past either end.
FileVersionDelegate::RowKind kindAt(const QModelIndex &index, int row)
{
    const QModelIndex other = index.siblingAtRow(row);
    return other.isValid() ? FileVersionDelegate::RowKind(other.data(FileVersionDelegate::KindRole).toInt())
                           : FileVersionDelegate::RowKind::Person;
}

} // namespace

FileVersionDelegate::FileVersionDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QSize FileVersionDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto kind = RowKind(index.data(KindRole).toInt());
    return {option.rect.width(), kind == RowKind::Person ? kPersonHeight : kCardHeight};
}

void FileVersionDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const Theme &theme = Theme::instance();
    const auto kind = RowKind(index.data(KindRole).toInt());
    const QRect rect = option.rect;
    const QString text = index.data(Qt::DisplayRole).toString();
    const QString when = index.data(WhenRole).toString();
    const int gap = theme.space(QStringLiteral("sm"));
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (kind == RowKind::Person) {
        const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
        const QRectF picture(rect.left() + gap, rect.center().y() - avatar / 2.0, avatar, avatar);
        paintAvatar(*painter, picture, text, index.data(EmailRole).toString());
        QFont nameFont = themeFont(QStringLiteral("sm"));
        nameFont.setBold(true);
        painter->setFont(nameFont);
        painter->setPen(theme.color(QStringLiteral("color.text.primary")));
        const QFontMetrics nameMetrics(nameFont);
        const int nameLeft = int(picture.right()) + gap;
        const int nameWidth = std::min(nameMetrics.horizontalAdvance(text) + 2, rect.right() - nameLeft - 80);
        painter->drawText(QRect(nameLeft, rect.top(), nameWidth, rect.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          nameMetrics.elidedText(text, Qt::ElideRight, nameWidth));
        painter->setFont(themeFont(QStringLiteral("sm")));
        painter->setPen(theme.color(QStringLiteral("color.text.muted")));
        painter->drawText(QRect(nameLeft + nameWidth + gap, rect.top(), rect.right() - nameLeft - nameWidth - gap, rect.height()),
                          Qt::AlignLeft | Qt::AlignVCenter, when);
        painter->restore();
        return;
    }

    const qreal markX = rect.left() + (kGutter - kMarkSide) / 2.0 + gap / 2.0;
    const QRectF mark(markX, rect.top() + 10, kMarkSide, kMarkSide);
    const qreal lineX = mark.center().x();
    painter->setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.5));
    if (kindAt(index, index.row() - 1) == RowKind::Version)
        painter->drawLine(QPointF(lineX, rect.top()), QPointF(lineX, mark.top()));
    if (kindAt(index, index.row() + 1) == RowKind::Version)
        painter->drawLine(QPointF(lineX, mark.bottom()), QPointF(lineX, rect.bottom() + 1));
    if (kind == RowKind::Now && !index.data(ChangedRole).toBool()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme.color(QStringLiteral("color.state.other")));
        const qreal radius = std::min<qreal>(theme.radius(QStringLiteral("sm")), kMarkSide / 4.0);
        painter->drawRoundedRect(mark, radius, radius);
        const QPixmap check = Icons::instance().pixmap(QStringLiteral("check"), kMarkSide, QStringLiteral("color.state.markInk"));
        painter->drawPixmap(mark.adjusted(3, 3, -3, -3), check, QRectF(check.rect()));
    } else {
        paintChangeBadge(*painter, mark, core::ChangeKind(index.data(ChangeRole).toInt()));
    }

    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const QRectF card = QRectF(rect).adjusted(kGutter + gap / 2.0, 3, -gap, -3);
    const qreal radius = theme.radius(QStringLiteral("md"));
    painter->setPen(selected ? QPen(theme.color(QStringLiteral("color.text.primary")), 1.5) : Qt::NoPen);
    painter->setBrush(theme.color(selected || hovered ? QStringLiteral("color.bg.cardHover") : QStringLiteral("color.bg.card")));
    painter->drawRoundedRect(card, radius, radius);

    QRectF words = card.adjusted(gap * 1.5, 6, -gap * 1.5, -6);
    const QPixmap thumbnail = index.data(Qt::DecorationRole).value<QIcon>().pixmap(QSize(40, 40), painter->device()->devicePixelRatioF());
    if (!thumbnail.isNull()) {
        const qreal side = words.height();
        QSizeF size = thumbnail.deviceIndependentSize();
        size.scale(side, side, Qt::KeepAspectRatio);
        const QRectF place(words.right() - side + (side - size.width()) / 2, words.top() + (side - size.height()) / 2,
                           size.width(), size.height());
        painter->drawPixmap(place, thumbnail, QRectF(thumbnail.rect()));
        words.setRight(words.right() - side - gap);
    }
    const QFont smallFont = themeFont(QStringLiteral("sm"));
    QFont titleFont = themeFont(QStringLiteral("md"));
    titleFont.setWeight(QFont::DemiBold);
    painter->setFont(smallFont);
    painter->setPen(theme.color(QStringLiteral("color.text.muted")));
    const QRectF top(words.left(), words.top(), words.width(), words.height() / 2);
    painter->drawText(top, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(smallFont).elidedText(when, Qt::ElideRight, int(top.width())));
    painter->setFont(titleFont);
    painter->setPen(theme.color(QStringLiteral("color.text.primary")));
    const QRectF bottom(words.left(), words.center().y(), words.width(), words.height() / 2);
    painter->drawText(bottom, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(titleFont).elidedText(text, Qt::ElideRight, int(bottom.width())));
    painter->restore();
}

} // namespace gitease::ui
