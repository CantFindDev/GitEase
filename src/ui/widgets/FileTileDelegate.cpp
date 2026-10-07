#include "ui/widgets/FileTileDelegate.h"

#include "core/fs/PathUtils.h"
#include "core/model/FileTreeModel.h"
#include "core/preview/FileKinds.h"
#include "ui/components/Paint.h"
#include "ui/components/RowDelegateBase.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOptionButton>

namespace gitease::ui {
namespace {

/// The tick box and change mark's side under the picture.
constexpr int kMarkSide = 16;

} // namespace

FileTileDelegate::FileTileDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QSize FileTileDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    const int pad = themeSpace(QStringLiteral("sm"));
    const int name = QFontMetrics(themeFont(QStringLiteral("md"))).height();
    return {m_side + 2 * pad, m_side + name + kMarkSide + 4 * pad};
}

QRect FileTileDelegate::tickRect(const QRect &tile) const
{
    const int pad = themeSpace(QStringLiteral("sm"));
    return {tile.left() + pad, tile.bottom() - pad - kMarkSide, kMarkSide, kMarkSide};
}

void FileTileDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const Theme &theme = Theme::instance();
    const QRect tile = option.rect.adjusted(2, 2, -2, -2);
    const int pad = themeSpace(QStringLiteral("sm"));
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const qreal radius = theme.radius(QStringLiteral("md"));
    painter->setPen(selected ? QPen(theme.color(QStringLiteral("color.text.primary")), 1.5) : Qt::NoPen);
    painter->setBrush(theme.color(selected || hovered ? QStringLiteral("color.bg.cardHover") : QStringLiteral("color.bg.card")));
    painter->drawRoundedRect(QRectF(tile), radius, radius);

    const QString path = index.data(core::FileTreeModel::PathRole).toString();
    const QRect pictureArea(tile.left() + pad, tile.top() + pad, tile.width() - 2 * pad, m_side - pad);
    QPixmap picture;
    if (!m_root.isEmpty() && core::mayHaveThumbnail(path)) {
        ThumbnailService &service = ThumbnailService::instance();
        if (!m_listening) {
            m_listening = true;
            connect(&service, &ThumbnailService::ready, this, [this] {
                if (auto *view = qobject_cast<QAbstractItemView *>(parent()))
                    view->viewport()->update();
            });
        }
        const qreal ratio = painter->device()->devicePixelRatioF();
        picture = service.thumbnail(core::PathUtils::absolutePath(m_root, path), int(m_side * ratio));
        picture.setDevicePixelRatio(ratio);
    }
    if (!picture.isNull()) {
        QRect fitted(QPoint(), picture.deviceIndependentSize().toSize().scaled(pictureArea.size(), Qt::KeepAspectRatio));
        fitted.moveCenter(pictureArea.center());
        painter->drawPixmap(fitted, picture);
    } else {
        QString icon = fileKindIcon(path);
        if (core::isUnrealAsset(path) && !m_root.isEmpty())
            icon = unrealKindIcon(ThumbnailService::instance().unrealKind(core::PathUtils::absolutePath(m_root, path)));
        const int side = std::min(pictureArea.width(), pictureArea.height()) / 2;
        const QRect place(pictureArea.center().x() - side / 2, pictureArea.center().y() - side / 2, side, side);
        painter->drawPixmap(place, Icons::instance().pixmap(icon, side, kindColorToken(icon)));
    }

    const QFont font = themeFont(QStringLiteral("md"));
    const QFontMetrics metrics(font);
    const QRect nameRect(tile.left() + pad, pictureArea.bottom() + pad, tile.width() - 2 * pad, metrics.height());
    const QString name = QFileInfo(path).fileName();
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString ending = dot > 0 ? name.mid(dot) : QString();
    const int endingWidth = fittingWidth(font, ending);
    const int stemWidth = std::min(fittingWidth(font, stem), nameRect.width() - endingWidth);
    painter->setFont(font);
    painter->setPen(theme.color(QStringLiteral("color.text.primary")));
    painter->drawText(QRect(nameRect.left(), nameRect.top(), stemWidth, nameRect.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      metrics.elidedText(stem, Qt::ElideMiddle, stemWidth));
    painter->setPen(theme.color(QStringLiteral("color.text.muted")));
    painter->drawText(QRect(nameRect.left() + stemWidth, nameRect.top(), endingWidth + 1, nameRect.height()),
                      Qt::AlignLeft | Qt::AlignVCenter, ending);

    QRect mark = tickRect(tile);
    const QVariant check = index.data(Qt::CheckStateRole);
    if (check.isValid()) {
        QStyleOptionButton box;
        box.rect = mark;
        box.state = QStyle::State_Enabled | (check.toInt() == Qt::Checked ? QStyle::State_On : QStyle::State_Off);
        const QWidget *widget = option.widget;
        (widget ? widget->style() : QApplication::style())->drawPrimitive(QStyle::PE_IndicatorCheckBox, &box, painter, widget);
        mark.translate(kMarkSide + pad / 2, 0);
    }
    const QVariant kind = index.data(core::FileTreeModel::KindRole);
    if (kind.isValid())
        paintChangeBadge(*painter, QRectF(mark), core::ChangeKind(kind.toInt()));
    painter->restore();
}

bool FileTileDelegate::editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                                   const QModelIndex &index)
{
    if (event->type() != QEvent::MouseButtonRelease && event->type() != QEvent::MouseButtonPress)
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    const auto *mouse = static_cast<QMouseEvent *>(event);
    const QVariant check = index.data(Qt::CheckStateRole);
    if (!check.isValid() || mouse->button() != Qt::LeftButton
        || !tickRect(option.rect.adjusted(2, 2, -2, -2)).contains(mouse->position().toPoint()))
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    if (event->type() == QEvent::MouseButtonRelease) {
        RowDelegateBase::markControlClick(option);
        model->setData(index, check.toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
    }
    return true;
}

} // namespace gitease::ui
