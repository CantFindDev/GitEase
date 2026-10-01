#include "ui/widgets/NoteCardView.h"

#include "core/i18n/Localization.h"
#include "core/notes/NoteRefs.h"
#include "ui/components/NoteLinks.h"
#include "ui/widgets/NoteCard.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDateTime>
#include <QMouseEvent>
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

} // namespace gitease::ui
