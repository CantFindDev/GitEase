#include "ui/components/RowDelegateBase.h"

#include "ui/components/HoverFader.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QPainter>

namespace gitease::ui {

QRect RowDelegateBase::cardRect(const QStyleOptionViewItem &option)
{
    const int gap = Theme::instance().size(QStringLiteral("rowGap"), 2);
    return option.rect.adjusted(0, gap / 2, 0, -(gap - gap / 2));
}

namespace {

constexpr char kControlClick[] = "gitease.controlClick";

} // namespace

bool RowDelegateBase::takeControlClick(QAbstractItemView *view)
{
    if (!view || !view->property(kControlClick).toBool())
        return false;
    view->setProperty(kControlClick, false);
    return true;
}

void RowDelegateBase::markControlClick(const QStyleOptionViewItem &option)
{
    if (auto *view = qobject_cast<QAbstractItemView *>(const_cast<QWidget *>(option.widget)))
        view->setProperty(kControlClick, true);
}

QRect RowDelegateBase::paintRowBackground(QPainter &painter, const QStyleOptionViewItem &option, RowSurface surface,
                                          const QString &fillToken)
{
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const qreal hover = selected ? 0.0 : HoverFader::amount(option);
    const QRect card = cardRect(option);
    if (surface == RowSurface::Card || selected || hover > 0) {
        CardStyle style;
        style.radiusToken = QStringLiteral("sm");
        style.fillToken = fillToken;
        style.selected = selected;
        style.hoverAmount = hover;
        paintCard(painter, card, style);
    }
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(painter, card, Theme::instance().radius(QStringLiteral("sm")));
    return card;
}

} // namespace gitease::ui
