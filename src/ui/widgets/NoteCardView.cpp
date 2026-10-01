#include "ui/widgets/NoteCardView.h"

#include "core/i18n/Localization.h"
#include "core/notes/NoteRefs.h"
#include "ui/components/NoteLinks.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/NoteCard.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDateTime>
#include <QMouseEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QPainter>

#include <algorithm>

namespace gitease::ui {

NoteCardView::NoteCardView(const core::Note &note, const QString &email, const QColor &accent, QWidget *parent)
    : QWidget(parent)
    , m_note(note)
    , m_email(email)
    , m_accent(accent)
{
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setAttribute(Qt::WA_Hover);
    setMouseTracking(true);
    if (!core::filesInNote(m_note.text).isEmpty())
        setFocusPolicy(Qt::TabFocus);
    setToolTip(core::readableNoteText(m_note.text));
    setAccessibleName(core::L(QStringLiteral("rail.note.accessible"),
                              {{QStringLiteral("author"), m_note.author},
                               {QStringLiteral("time"), TimelineDelegate::friendlyTime(m_note.when, QDateTime::currentDateTime())},
                               {QStringLiteral("text"), core::readableNoteText(m_note.text)}}));
}

int NoteCardView::heightForWidth(int width) const
{
    return NoteCard::height(m_note, width, NoteCard::compact());
}

QSize NoteCardView::sizeHint() const
{
    const int width = std::max(this->width(), 240);
    return {width, heightForWidth(width)};
}

void NoteCardView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    NoteCard::paint(painter, rect(), m_note, m_email, m_accent, NoteCard::compact(), false, underMouse(), false);
    const QList<std::pair<QString, QRectF>> refs = NoteCard::fileRefRects(rect(), m_note, NoteCard::compact());
    if (hasFocus() && m_focusedRef >= 0 && m_focusedRef < refs.size())
        paintFocusRing(painter, refs.at(m_focusedRef).second.toAlignedRect().adjusted(-2, -1, 2, 1),
                       Theme::instance().radius(QStringLiteral("sm")));
}

void NoteCardView::mouseReleaseEvent(QMouseEvent *event)
{
    const QString path = NoteCard::fileRefAt(rect(), m_note, NoteCard::compact(), event->position().toPoint());
    if (path.isEmpty() || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    NoteLinks::instance().activate(this, path, m_note.snapshotId);
    event->accept();
}

void NoteCardView::mouseMoveEvent(QMouseEvent *event)
{
    const bool overRef = !NoteCard::fileRefAt(rect(), m_note, NoteCard::compact(), event->position().toPoint()).isEmpty();
    setCursor(overRef ? Qt::PointingHandCursor : Qt::ArrowCursor);
    QWidget::mouseMoveEvent(event);
}

bool NoteCardView::focusNextPrevChild(bool next)
{
    const qsizetype count = NoteCard::fileRefRects(rect(), m_note, NoteCard::compact()).size();
    const int wanted = m_focusedRef + (next ? 1 : -1);
    if (hasFocus() && wanted >= 0 && wanted < count) {
        m_focusedRef = wanted;
        update();
        return true;
    }
    return QWidget::focusNextPrevChild(next);
}

void NoteCardView::keyPressEvent(QKeyEvent *event)
{
    const QList<std::pair<QString, QRectF>> refs = NoteCard::fileRefRects(rect(), m_note, NoteCard::compact());
    const int key = event->key();
    if ((key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) && m_focusedRef >= 0 && m_focusedRef < refs.size()) {
        NoteLinks::instance().activate(this, refs.at(m_focusedRef).first, m_note.snapshotId);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void NoteCardView::focusInEvent(QFocusEvent *event)
{
    const qsizetype count = NoteCard::fileRefRects(rect(), m_note, NoteCard::compact()).size();
    m_focusedRef = event->reason() == Qt::BacktabFocusReason ? int(count) - 1 : 0;
    QWidget::focusInEvent(event);
    update();
}

void NoteCardView::focusOutEvent(QFocusEvent *event)
{
    QWidget::focusOutEvent(event);
    update();
}

} // namespace gitease::ui
