#include "ui/components/HoverFader.h"

#include "ui/theme/Motion.h"

#include <QAbstractItemView>
#include <QHoverEvent>
#include <QStyleOptionViewItem>

namespace gitease::ui {

HoverFader::HoverFader(QAbstractItemView *view)
    : QObject(view)
    , m_view(view)
    , m_fadeIn(new Motion::Tween(view->viewport(), QStringLiteral("fast")))
    , m_fadeOut(new Motion::Tween(view->viewport(), QStringLiteral("fast")))
{
    view->viewport()->installEventFilter(this);
}

qreal HoverFader::amount(const QStyleOptionViewItem &option)
{
    auto *view = qobject_cast<QAbstractItemView *>(const_cast<QWidget *>(option.widget));
    if (!view)
        return option.state.testFlag(QStyle::State_MouseOver) ? 1.0 : 0.0;
    auto *fader = view->findChild<HoverFader *>(QString(), Qt::FindDirectChildrenOnly);
    if (!fader) {
        fader = new HoverFader(view);
        return option.state.testFlag(QStyle::State_MouseOver) ? 1.0 : 0.0;
    }
    if (option.index.isValid() && option.index == fader->m_in)
        return fader->m_fadeIn->value();
    if (option.index.isValid() && option.index == fader->m_out)
        return fader->m_fadeOut->value();
    return 0.0;
}

bool HoverFader::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view->viewport()) {
        if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverEnter)
            hoverOn(m_view->indexAt(static_cast<QHoverEvent *>(event)->position().toPoint()));
        else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Leave)
            hoverOn({});
    }
    return QObject::eventFilter(watched, event);
}

void HoverFader::hoverOn(const QModelIndex &index)
{
    if (QPersistentModelIndex(index) == m_in)
        return;
    if (m_in.isValid()) {
        m_out = m_in;
        m_fadeOut->jumpTo(m_fadeIn->value());
        m_fadeOut->animateTo(0.0);
    }
    m_in = index;
    m_fadeIn->jumpTo(0.0);
    if (index.isValid())
        m_fadeIn->animateTo(1.0);
}

} // namespace gitease::ui
