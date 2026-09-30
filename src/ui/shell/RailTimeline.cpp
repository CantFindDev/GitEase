#include "ui/theme/Motion.h"
#include "ui/components/HoverFader.h"
#include "ui/shell/RailTimeline.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/KeptWorkText.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/NoteCard.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QDateTime>
#include <QPainter>
#include <QPainterPath>
#include <QLocale>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

/// How long a new snapshot's highlight lasts, and when placeholder cards appear during a first load.
constexpr qint64 kArrivalMs = 1000;
constexpr qint64 kPlaceholderDelayMs = 150;
/// How often a just-arrived row is redrawn while it opens and fades.
constexpr int kArrivalFrameMs = 16;
constexpr int kPlaceholderRows = 6;
/// Past this many rows a new snapshot's row appears at once instead of opening, because opening
/// lays the whole rail out again every frame.
constexpr int kMaxRowsForGrowing = 3000;

/// The full height of a snapshot or put-aside row in the rail.
int snapshotRowHeight()
{
    const Theme &theme = Theme::instance();
    return theme.rowHeight(QStringLiteral("row.timeline"), themeFont(QStringLiteral("md")), themeSpace(QStringLiteral("sm")))
        + theme.size(QStringLiteral("rowGap"), 2);
}

// A row's facts in the colour of the text around them.
QColor token(const char *name)
{
    return Theme::instance().color(QString::fromLatin1(name));
}

// The width of the lane column the snapshot cards hang from.
int laneIndent()
{
    return Theme::instance().size(QStringLiteral("lane.indent"), 40);
}

} // namespace

// ---- Model ----

void RailModel::setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside,
                           const QSet<QString> &expandedIncoming, const core::NotesBySnapshot &notes,
                           const QSet<QString> &collapsedNotes)
{
    beginResetModel();
    m_history = history;
    m_notes = notes;
    m_emailByUserId.clear();
    if (!notes.isEmpty()) {
        QSet<QString> seen;
        for (const core::TimelineRow &row : history.rows) {
            const QString &email = row.snapshot.authorEmail;
            if (row.isKept || email.isEmpty() || seen.contains(email))
                continue;
            seen.insert(email);
            m_emailByUserId.insert(core::noteUserId(email), email);
        }
    }
    m_changedFiles = changedFiles;
    m_toDecide = toDecide;
    core::RailInput input;
    input.changedFileCount = changedFiles;
    input.toDecide = toDecide;
    input.history = history;
    input.showPutAside = showPutAside;
    input.incoming = history.incoming;
    input.expandedIncoming = expandedIncoming;
    input.notes = notes;
    input.collapsedNotes = collapsedNotes;
    m_rows = core::buildRail(input);
    endResetModel();
}

int RailModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

const core::RailRow *RailModel::railRow(int row) const
{
    return row >= 0 && row < m_rows.size() ? &m_rows.at(row) : nullptr;
}

const core::TimelineRow *RailModel::timelineRow(int row) const
{
    const core::RailRow *rail = railRow(row);
    if (!rail || rail->timelineRow < 0 || rail->timelineRow >= m_history.rows.size())
        return nullptr;
    return &m_history.rows.at(rail->timelineRow);
}

const core::Snapshot *RailModel::incomingSnapshot(int row) const
{
    const core::RailRow *rail = railRow(row);
    if (!rail || rail->incomingIndex < 0 || rail->incomingIndex >= m_history.incoming.size())
        return nullptr;
    return &m_history.incoming.at(rail->incomingIndex);
}

const core::Note *RailModel::note(int row) const
{
    const core::RailRow *rail = railRow(row);
    if (!rail || rail->kind != core::RailRow::Kind::Note)
        return nullptr;
    const auto notes = m_notes.constFind(rail->noteSnapshot);
    if (notes == m_notes.constEnd() || rail->noteIndex < 0 || rail->noteIndex >= notes->size())
        return nullptr;
    return &notes->at(rail->noteIndex);
}

int RailModel::rowForIncoming(const QString &snapshotId) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        const core::Snapshot *snapshot = incomingSnapshot(i);
        if (snapshot && snapshot->id == snapshotId)
            return i;
    }
    return -1;
}

int RailModel::rowForIncomingRun(const QString &key) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        const core::RailRow &row = m_rows.at(i);
        if (row.kind == core::RailRow::Kind::IncomingSummary && row.runKey == key)
            return i;
    }
    return -1;
}

QColor RailModel::currentLaneColor() const
{
    for (const core::TimelineLane &lane : m_history.lanes) {
        if (lane.isCurrent)
            return TimelineDelegate::laneColor(lane.colorIndex);
    }
    return TimelineDelegate::laneColor(m_history.lanes.isEmpty() ? 0 : m_history.lanes.first().colorIndex);
}

int RailModel::rowForSnapshot(const QString &snapshotId) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        const core::TimelineRow *entry = timelineRow(i);
        if (entry && !entry->isKept && entry->snapshot.id == snapshotId)
            return i;
    }
    return -1;
}

int RailModel::rowForKept(const QString &ref) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        const core::TimelineRow *entry = timelineRow(i);
        if (entry && entry->isKept && entry->kept.ref == ref)
            return i;
    }
    return -1;
}

Qt::ItemFlags RailModel::flags(const QModelIndex &index) const
{
    const core::RailRow *row = railRow(index.row());
    if (!row || !row->selectable())
        return Qt::ItemIsEnabled; // author headers are read, not picked
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QString RailModel::accessibleText(int row) const
{
    const core::RailRow *rail = railRow(row);
    if (!rail)
        return {};
    const QDateTime now = QDateTime::currentDateTime();
    switch (rail->kind) {
    case core::RailRow::Kind::ChangedFiles:
        return core::L(QStringLiteral("rail.changed.title")) + QStringLiteral(": ")
            + (m_changedFiles > 0 ? core::Ln(QStringLiteral("rail.changed.count"), m_changedFiles,
                                             {{QStringLiteral("count"), m_changedFiles}})
                                  : core::L(QStringLiteral("rail.changed.none")));
    case core::RailRow::Kind::AuthorHeader:
        return core::Ln(QStringLiteral("rail.row.author"), rail->runLength,
                        {{QStringLiteral("author"), rail->author},
                         {QStringLiteral("time"), TimelineDelegate::friendlyTime(rail->when, now)},
                         {QStringLiteral("count"), rail->runLength}});
    case core::RailRow::Kind::SectionLabel:
        return core::L(QStringLiteral("rail.incoming.label"));
    case core::RailRow::Kind::IncomingSummary:
        return core::Ln(QStringLiteral("rail.incoming.summaryName"), rail->runLength,
                        {{QStringLiteral("author"), rail->author},
                         {QStringLiteral("time"), TimelineDelegate::friendlyTime(rail->when, now)},
                         {QStringLiteral("count"), rail->runLength}})
            + QStringLiteral(", ")
            + core::L(rail->expanded ? QStringLiteral("rail.incoming.open") : QStringLiteral("rail.incoming.closed"));
    case core::RailRow::Kind::Note:
        if (const core::Note *written = note(row)) {
            QString text = core::L(QStringLiteral("rail.note.accessible"),
                                   {{QStringLiteral("author"), written->author},
                                    {QStringLiteral("time"), TimelineDelegate::friendlyTime(written->when, now)},
                                    {QStringLiteral("text"), written->text}});
            if (!written->file.isEmpty())
                text += QStringLiteral(", ") + core::L(QStringLiteral("rail.note.onFile"), {{QStringLiteral("file"), written->file}});
            return text;
        }
        return {};
    case core::RailRow::Kind::IncomingSnapshot:
        if (const core::Snapshot *snapshot = incomingSnapshot(row)) {
            return core::L(QStringLiteral("rail.row.snapshotName"), {{QStringLiteral("title"), snapshot->subject}})
                + QStringLiteral(", ")
                + core::L(QStringLiteral("rail.row.snapshotDescription"),
                          {{QStringLiteral("author"), snapshot->authorName},
                           {QStringLiteral("time"), TimelineDelegate::friendlyTime(snapshot->when, now)}})
                + QStringLiteral(", ") + core::L(QStringLiteral("rail.incoming.notGotYet"));
        }
        return {};
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside:
        break;
    }
    const core::TimelineRow *entry = timelineRow(row);
    if (!entry)
        return {};
    if (entry->isKept)
        return KeptWorkText::title(entry->kept) + QStringLiteral(", ") + KeptWorkText::reason(entry->kept);
    QString text = core::L(QStringLiteral("rail.row.snapshotName"), {{QStringLiteral("title"), entry->snapshot.subject}})
        + QStringLiteral(", ")
        + core::L(QStringLiteral("rail.row.snapshotDescription"),
                  {{QStringLiteral("author"), entry->snapshot.authorName},
                   {QStringLiteral("time"), TimelineDelegate::friendlyTime(entry->snapshot.when, now)}});
    if (entry->notUploaded)
        text += QStringLiteral(", ") + core::L(QStringLiteral("rail.notUploaded"));
    if (rail->noteCount > 0) {
        text += QStringLiteral(", ") + core::Ln(rail->notesOpen ? QStringLiteral("rail.note.countShown") : QStringLiteral("rail.note.countHidden"),
                                               rail->noteCount, {{QStringLiteral("count"), rail->noteCount}});
    }
    return text;
}

QVariant RailModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    switch (role) {
    case Qt::AccessibleTextRole:
        return accessibleText(index.row());
    case Qt::ToolTipRole: {
        if (railRow(index.row()) && railRow(index.row())->kind == core::RailRow::Kind::Note)
            return accessibleText(index.row());
        const core::TimelineRow *entry = timelineRow(index.row());
        const core::Snapshot *snapshot = incomingSnapshot(index.row());
        if (entry && !entry->isKept)
            snapshot = &entry->snapshot;
        if (!snapshot)
            return accessibleText(index.row());
        QString tip = snapshot->subject;
        const QString rest = snapshot->description.section(QLatin1Char('\n'), 1).trimmed();
        if (!rest.isEmpty())
            tip += QLatin1Char('\n') + rest.section(QLatin1Char('\n'), 0, 0);
        tip += QLatin1Char('\n') + core::L(QStringLiteral("history.savedByPersonSnapshot"),
                                          {{QStringLiteral("person"), snapshot->authorName},
                                           {QStringLiteral("snapshot"), QLocale().toString(snapshot->when, QLocale::LongFormat)}});
        if (!entry)
            tip += QLatin1Char('\n') + core::L(QStringLiteral("rail.incoming.hint"));
        return tip;
    }
    default:
        return {};
    }
}

// ---- Delegate ----

QSize RailDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const RailModel *>(index.model());
    const core::RailRow *row = model ? model->railRow(index.row()) : nullptr;
    const Theme &theme = Theme::instance();
    const int width = option.rect.width();
    if (!row)
        return {width, 0};
    switch (row->kind) {
    case core::RailRow::Kind::ChangedFiles: {
        const int padding = themeSpace(QStringLiteral("md"));
        const int height = QFontMetrics(themeFont(QStringLiteral("lg"))).height()
            + QFontMetrics(themeFont(QStringLiteral("sm"))).height() + 2 * padding;
        return {width, std::max(56, height) + themeSpace(QStringLiteral("sm"))};
    }
    case core::RailRow::Kind::AuthorHeader:
    case core::RailRow::Kind::IncomingSummary:
        return {width, theme.rowHeight(QStringLiteral("row.authorHeader"), themeFont(QStringLiteral("md")),
                                       themeSpace(QStringLiteral("xs")))
                           + themeSpace(QStringLiteral("xs"))};
    case core::RailRow::Kind::SectionLabel:
        return {width, QFontMetrics(themeFont(QStringLiteral("sm"))).height() + themeSpace(QStringLiteral("md"))
                           + themeSpace(QStringLiteral("sm"))};
    case core::RailRow::Kind::Note: {
        const core::Note *note = model->note(index.row());
        const auto *view = qobject_cast<const QAbstractItemView *>(option.widget);
        int available = width;
        if (view) {
            const QScrollBar *bar = view->verticalScrollBar();
            available = view->viewport()->width()
                - (bar->isVisible() ? 0 : view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar));
        }
        return {width, note ? noteHeight(*note, available) : 0};
    }
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside:
    case core::RailRow::Kind::IncomingSnapshot:
        break;
    }
    const int full = snapshotRowHeight();
    const auto *view = qobject_cast<const RailTimeline *>(option.widget);
    const core::TimelineRow *entry = model->timelineRow(index.row());
    if (!view || !entry)
        return {width, full};
    return {width, std::max(1, int(std::lround(full * view->growAmount(entry->snapshot.id))))};
}

void RailDelegate::paint(QPainter *painter, const QStyleOptionViewItem &viewOption, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const RailModel *>(index.model());
    const core::RailRow *row = model ? model->railRow(index.row()) : nullptr;
    if (!row)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    QStyleOptionViewItem option(viewOption);
    option.index = index;
    switch (row->kind) {
    case core::RailRow::Kind::ChangedFiles:
        paintChangedFiles(painter, option, *model);
        break;
    case core::RailRow::Kind::AuthorHeader:
        paintAuthor(painter, option, *row);
        break;
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside: {
        const auto *view = qobject_cast<const RailTimeline *>(option.widget);
        const core::TimelineRow *entry = model->timelineRow(index.row());
        const qreal grown = view && entry ? view->growAmount(entry->snapshot.id) : 1.0;
        if (grown < 1.0) {
            painter->setClipRect(option.rect);
            painter->setOpacity(grown);
            option.rect.setHeight(snapshotRowHeight());
        }
        paintSnapshot(painter, option, *model, index.row());
        break;
    }
    case core::RailRow::Kind::SectionLabel:
        paintSectionLabel(painter, option);
        break;
    case core::RailRow::Kind::IncomingSummary:
        paintIncomingSummary(painter, option, *row);
        break;
    case core::RailRow::Kind::IncomingSnapshot:
        paintIncomingSnapshot(painter, option, *model, index.row());
        break;
    case core::RailRow::Kind::Note:
        paintNote(painter, option, *model, index.row());
        break;
    }
    painter->restore();
}

void RailDelegate::paintChangedFiles(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model) const
{
    const Theme &theme = Theme::instance();
    const QRect card = option.rect.adjusted(0, 0, 0, -themeSpace(QStringLiteral("sm")));
    CardStyle style;
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    style.fillToken = QStringLiteral("color.bg.raised");
    paintCard(*painter, card, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("md")));

    const int padding = themeSpace(QStringLiteral("md"));
    const bool changed = model.changedFiles() > 0;
    const QString ink = changed ? QStringLiteral("color.state.modified") : QStringLiteral("color.text.muted");
    const int iconSize = theme.size(QStringLiteral("icon.sm"), 16);
    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
    const QFontMetrics titleMetrics(titleFont);
    const QRect inner = card.adjusted(padding, padding, -padding, -padding);
    painter->drawPixmap(QRect(inner.left(), inner.top() + (titleMetrics.height() - iconSize) / 2, iconSize, iconSize),
                        Icons::instance().pixmap(QStringLiteral("changed-files"), iconSize, ink));
    painter->setFont(titleFont);
    painter->setPen(changed ? theme.color(ink) : theme.color(QStringLiteral("color.text.primary")));
    const int textLeft = inner.left() + iconSize + themeSpace(QStringLiteral("sm"));
    painter->drawText(QRect(textLeft, inner.top(), inner.right() - textLeft, titleMetrics.height()),
                      Qt::AlignLeft | Qt::AlignVCenter, core::L(QStringLiteral("rail.changed.title")));

    // "10 files", then "· 2 to decide" in the decision colour when there are some.
    const QFont small = themeFont(QStringLiteral("sm"));
    painter->setFont(small);
    const QFontMetrics smallMetrics(small);
    const int y = inner.top() + titleMetrics.height();
    QString count = changed ? core::Ln(QStringLiteral("rail.changed.count"), model.changedFiles(),
                                       {{QStringLiteral("count"), model.changedFiles()}})
                            : core::L(QStringLiteral("rail.changed.none"));
    painter->setPen(theme.color(QStringLiteral("color.text.muted")));
    painter->drawText(QRect(textLeft, y, inner.right() - textLeft, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter, count);
    if (model.toDecide() > 0) {
        const int after = textLeft + smallMetrics.horizontalAdvance(count);
        painter->setPen(theme.color(QStringLiteral("color.state.conflict")));
        painter->drawText(QRect(after, y, inner.right() - after, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          QStringLiteral(" · ") + core::Ln(QStringLiteral("rail.changed.toDecide"), model.toDecide(),
                                                                {{QStringLiteral("count"), model.toDecide()}}));
    }
}

void RailDelegate::paintAuthor(QPainter *painter, const QStyleOptionViewItem &option, const core::RailRow &row) const
{
    const Theme &theme = Theme::instance();
    const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
    const QRect rect = option.rect.adjusted(0, themeSpace(QStringLiteral("xs")), 0, 0);
    const int centre = laneIndent() / 2;
    paintAvatar(*painter, QRectF(rect.left() + centre - avatar / 2.0, rect.center().y() - avatar / 2.0, avatar, avatar),
                row.author, row.email);
    QFont nameFont = themeFont(QStringLiteral("md"));
    nameFont.setBold(true);
    const QFontMetrics nameMetrics(nameFont);
    const int left = rect.left() + laneIndent();
    const QString time = TimelineDelegate::friendlyTime(row.when, QDateTime::currentDateTime());
    const QFont timeFont = themeFont(QStringLiteral("sm"));
    const int timeWidth = QFontMetrics(timeFont).horizontalAdvance(time);
    const int nameWidth = std::min(fittingWidth(nameFont, row.author), rect.right() - left - timeWidth - 8);
    painter->setFont(nameFont);
    painter->setPen(theme.color(QStringLiteral("color.text.primary")));
    painter->drawText(QRect(left, rect.top(), nameWidth, rect.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      nameMetrics.elidedText(row.author, Qt::ElideRight, nameWidth));
    painter->setFont(timeFont);
    painter->setPen(theme.color(QStringLiteral("color.text.muted")));
    painter->drawText(QRect(left + nameWidth + 8, rect.top(), timeWidth + 2, rect.height()), Qt::AlignLeft | Qt::AlignVCenter, time);
}

void RailDelegate::paintSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const
{
    const Theme &theme = Theme::instance();
    const core::RailRow *rail = model.railRow(row);
    const core::TimelineRow *entry = model.timelineRow(row);
    if (!rail || !entry)
        return;
    const bool kept = entry->isKept;
    const int gap = theme.size(QStringLiteral("rowGap"), 2);
    const QRect rect = option.rect.adjusted(0, 0, 0, -gap);
    const int indent = laneIndent();
    const int laneX = rect.left() + indent / 2;
    const int nodeY = rect.center().y();
    const core::TimelineLane lane = model.history().lanes.value(entry->lane);
    const QColor laneColor = kept ? token("color.keptWork") : TimelineDelegate::laneColor(lane.colorIndex);

    // The lane through the run, joining this snapshot's node to its neighbours.
    if (!kept) {
        painter->setPen(QPen(laneColor, theme.size(QStringLiteral("lane.width"), 2)));
        const int top = rail->firstInRun ? nodeY : option.rect.top();
        const bool notesBelow = rail->noteCount > 0 && rail->notesOpen;
        const int bottom = rail->lastInRun && !notesBelow ? nodeY : option.rect.bottom() + 1;
        if (bottom > top)
            painter->drawLine(QPointF(laneX, top), QPointF(laneX, bottom));
    }

    // The node: its shape carries the meaning, so colour is never the only cue (docs/ui/04 §7).
    const qreal node = theme.size(QStringLiteral("lane.node"), 9);
    const bool here = !kept && rail->here;
    if (kept) {
        const int icon = theme.size(QStringLiteral("glyph"), 12);
        painter->drawPixmap(QRect(laneX - icon / 2, nodeY - icon / 2, icon, icon),
                            Icons::instance().pixmap(QStringLiteral("put-aside"), icon, laneColor));
    } else {
        QPainterPath diamond;
        diamond.moveTo(laneX, nodeY - node / 2 - 1);
        diamond.lineTo(laneX + node / 2 + 1, nodeY);
        diamond.lineTo(laneX, nodeY + node / 2 + 1);
        diamond.lineTo(laneX - node / 2 - 1, nodeY);
        diamond.closeSubpath();
        painter->setPen(QPen(laneColor, 1.5));
        painter->setBrush(entry->notUploaded ? token("color.bg.base") : laneColor);
        painter->drawPath(diamond);
        if (here) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(laneColor, 1.5));
            painter->drawEllipse(QPointF(laneX, nodeY), node, node);
        }
    }

    // The card.
    const QRect card(rect.left() + indent, rect.top(), rect.width() - indent, rect.height());
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.panel");
    style.radiusToken = QStringLiteral("sm");
    if (const auto *view = qobject_cast<const RailTimeline *>(option.widget); view && !kept)
        style.arrival = view->arrivalAmount(entry->snapshot.id);
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    paintCard(*painter, card, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    QRect text = card.adjusted(padding, 0, -padding, 0);

    // Right-hand marks: "not uploaded yet", "you are here", "from ada-edits".
    const QFont small = themeFont(QStringLiteral("sm"));
    if (!kept && rail->noteCount > 0) {
        const QRect toggle = noteToggleRect(option.rect);
        const int glyph = theme.size(QStringLiteral("glyph"), 12);
        painter->drawPixmap(QRect(toggle.left(), toggle.center().y() - glyph / 2, glyph, glyph),
                            Icons::instance().pixmap(rail->notesOpen ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"),
                                                     glyph, QStringLiteral("color.text.muted")));
        painter->setFont(small);
        painter->setPen(token("color.text.muted"));
        painter->drawText(toggle.adjusted(glyph + themeSpace(QStringLiteral("xs")), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          QString::number(rail->noteCount));
        text.setRight(toggle.left() - themeSpace(QStringLiteral("xs")));
    }
    QStringList chips;
    if (here)
        chips << core::L(QStringLiteral("rail.youAreHere"));
    if (!kept && !entry->cameFrom.isEmpty())
        chips << core::L(QStringLiteral("rail.fromVersion"), {{QStringLiteral("version"), entry->cameFrom}});
    for (const QString &chip : std::as_const(chips)) {
        const QSizeF size = chipSize(chip, small, here && chip == chips.first() ? ChipStyle::Accent : ChipStyle::Version);
        if (text.width() - size.width() < 80)
            break;
        const QRectF at(text.right() - size.width(), text.center().y() - size.height() / 2, size.width(), size.height());
        const bool accent = here && chip == chips.first();
        paintChip(*painter, at, chip, small, accent ? ChipStyle::Accent : ChipStyle::Version,
                  accent ? QColor() : TimelineDelegate::laneColor(entry->cameFromColor));
        text.setRight(int(at.left()) - 4);
    }
    if (!kept && entry->notUploaded) {
        const int icon = theme.size(QStringLiteral("glyph"), 12);
        painter->drawPixmap(QRect(text.right() - icon, text.center().y() - icon / 2, icon, icon),
                            Icons::instance().pixmap(QStringLiteral("publish"), icon, QStringLiteral("color.text.muted")));
        text.setRight(text.right() - icon - 4);
    }

    const QString title = kept ? KeptWorkText::title(entry->kept) : entry->snapshot.subject;
    QFont titleFont = themeFont(QStringLiteral("md"));
    const QFontMetrics metrics(titleFont);
    painter->setFont(titleFont);
    painter->setPen(kept ? laneColor : token("color.text.primary"));
    painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(title, Qt::ElideRight, text.width()));
}

int RailDelegate::noteHeight(const core::Note &note, int width)
{
    const Theme &theme = Theme::instance();
    const int cardWidth = width - laneIndent() - theme.size(QStringLiteral("note.indent"), 24);
    return NoteCard::height(note, cardWidth, NoteCard::compact()) + theme.size(QStringLiteral("rowGap"), 2);
}

void RailDelegate::paintNote(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const
{
    const Theme &theme = Theme::instance();
    const core::RailRow *rail = model.railRow(row);
    const core::Note *note = model.note(row);
    const core::TimelineRow *entry = model.timelineRow(row);
    if (!rail || !note || !entry)
        return;
    const int indent = laneIndent();
    const int childIndent = theme.size(QStringLiteral("note.indent"), 24);
    const int laneX = option.rect.left() + indent / 2;
    const QColor laneColor = TimelineDelegate::laneColor(model.history().lanes.value(entry->lane).colorIndex);
    const int gap = theme.size(QStringLiteral("rowGap"), 2);
    const NoteCard::Style style = NoteCard::compact();
    const QRect card(option.rect.left() + indent + childIndent, option.rect.top(),
                     option.rect.width() - indent - childIndent, option.rect.height() - gap);
    const int elbowY = card.top() + style.padding + std::max(style.avatar, QFontMetrics(themeFont(style.fontToken)).height()) / 2;

    const qreal laneWidth = theme.size(QStringLiteral("lane.width"), 2);
    painter->setPen(QPen(laneColor, laneWidth));
    painter->drawLine(QPointF(laneX, option.rect.top()), QPointF(laneX, rail->laneThrough ? option.rect.bottom() + 1 : elbowY));
    QColor elbow = laneColor;
    elbow.setAlphaF(0.6f);
    painter->setPen(QPen(elbow, laneWidth / 1.5));
    painter->drawLine(QPointF(laneX, elbowY), QPointF(card.left(), elbowY));

    NoteCard::paint(*painter, card, *note, model.emailForUserId(note->userId), laneColor, style,
                    option.state.testFlag(QStyle::State_Selected), option.state.testFlag(QStyle::State_MouseOver),
                    option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange));
}

QRect RailDelegate::noteToggleRect(const QRect &rowRect)
{
    const Theme &theme = Theme::instance();
    const QRect rect = rowRect.adjusted(0, 0, 0, -theme.size(QStringLiteral("rowGap"), 2));
    const int width = theme.size(QStringLiteral("glyph"), 12) + themeSpace(QStringLiteral("xs"))
        + QFontMetrics(themeFont(QStringLiteral("sm"))).horizontalAdvance(QStringLiteral("99"));
    return {rect.right() - themeSpace(QStringLiteral("sm")) - width, rect.top(), width, rect.height()};
}

void RailDelegate::paintSectionLabel(QPainter *painter, const QStyleOptionViewItem &option) const
{
    QFont font = themeFont(QStringLiteral("sm"));
    font.setBold(true);
    font.setCapitalization(QFont::AllUppercase);
    font.setLetterSpacing(QFont::PercentageSpacing, 108);
    const QRect rect = option.rect.adjusted(themeSpace(QStringLiteral("xs")), themeSpace(QStringLiteral("md")), 0, 0);
    painter->setFont(font);
    painter->setPen(token("color.text.muted"));
    painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, core::L(QStringLiteral("rail.incoming.label")));
}

void RailDelegate::paintIncomingSummary(QPainter *painter, const QStyleOptionViewItem &option, const core::RailRow &row) const
{
    const Theme &theme = Theme::instance();
    const QRect rect = option.rect.adjusted(0, themeSpace(QStringLiteral("xs")), 0, 0);
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.base");
    style.radiusToken = QStringLiteral("sm");
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    if (style.selected || style.hoverAmount > 0)
        paintCard(*painter, rect, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, rect, theme.radius(QStringLiteral("sm")));

    const int indent = laneIndent();
    const int chevron = theme.size(QStringLiteral("icon.sm"), 16);
    const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
    painter->drawPixmap(QRect(rect.left() + (indent / 2 - chevron) / 2 + themeSpace(QStringLiteral("xs")),
                              rect.center().y() - chevron / 2, chevron, chevron),
                        Icons::instance().pixmap(row.expanded ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"),
                                                 chevron, QStringLiteral("color.text.muted")));
    paintAvatar(*painter, QRectF(rect.left() + indent * 3 / 4.0 - avatar / 2.0, rect.center().y() - avatar / 2.0, avatar, avatar),
                row.author, row.email);

    const int left = rect.left() + indent + themeSpace(QStringLiteral("sm"));
    const QString count = QStringLiteral(" · ")
        + core::Ln(QStringLiteral("rail.incoming.count"), row.runLength, {{QStringLiteral("count"), row.runLength}});
    QFont nameFont = themeFont(QStringLiteral("md"));
    nameFont.setBold(true);
    const QFont restFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics restMetrics(restFont);
    const QFontMetrics nameMetrics(nameFont);
    QString rest = count + QStringLiteral(" · ") + TimelineDelegate::friendlyTime(row.when, QDateTime::currentDateTime());
    if (nameMetrics.horizontalAdvance(row.author) + restMetrics.horizontalAdvance(rest) > rect.right() - left)
        rest = count;
    const int restWidth = restMetrics.horizontalAdvance(rest);
    const int nameWidth = std::max(0, std::min(fittingWidth(nameFont, row.author), rect.right() - left - restWidth));
    painter->setFont(nameFont);
    painter->setPen(token("color.text.primary"));
    painter->drawText(QRect(left, rect.top(), nameWidth, rect.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      nameMetrics.elidedText(row.author, Qt::ElideRight, nameWidth));
    painter->setFont(restFont);
    painter->setPen(token("color.text.muted"));
    painter->drawText(QRect(left + nameWidth, rect.top(), std::max(0, rect.right() - left - nameWidth), rect.height()),
                      Qt::AlignLeft | Qt::AlignVCenter, rest);
}

void RailDelegate::paintIncomingSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const
{
    const Theme &theme = Theme::instance();
    const core::Snapshot *snapshot = model.incomingSnapshot(row);
    if (!snapshot)
        return;
    const int gap = theme.size(QStringLiteral("rowGap"), 2);
    const QRect rect = option.rect.adjusted(0, 0, 0, -gap);
    const int indent = laneIndent();
    const int laneX = rect.left() + indent / 2;
    const int nodeY = rect.center().y();
    const QColor laneColor = model.currentLaneColor();

    painter->setPen(QPen(laneColor, theme.size(QStringLiteral("lane.width"), 2), Qt::DotLine));
    painter->drawLine(QPointF(laneX, option.rect.top()), QPointF(laneX, option.rect.bottom() + 1));
    const int icon = theme.size(QStringLiteral("glyph"), 12) + 2;
    painter->setPen(Qt::NoPen);
    painter->setBrush(token("color.bg.base"));
    painter->drawEllipse(QRectF(laneX - icon / 2.0 - 2, nodeY - icon / 2.0 - 2, icon + 4, icon + 4));
    painter->drawPixmap(QRect(laneX - icon / 2, nodeY - icon / 2, icon, icon),
                        Icons::instance().pixmap(QStringLiteral("get"), icon, laneColor));

    const QRect card(rect.left() + indent, rect.top(), rect.width() - indent, rect.height());
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.base");
    style.radiusToken = QStringLiteral("sm");
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    paintCard(*painter, card, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    const QRect text = card.adjusted(padding, 0, -padding, 0);
    const QFont font = themeFont(QStringLiteral("md"));
    painter->setFont(font);
    painter->setPen(token("color.text.muted"));
    painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(font).elidedText(snapshot->subject, Qt::ElideRight, text.width()));
}

// ---- The list ----

RailTimeline::RailTimeline(core::IGitBackend &backend, QWidget *parent)
    : QListView(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_model(new RailModel(this))
    , m_arrivalTimer(new QTimer(this))
{
    m_arrivalTimer->setInterval(kArrivalFrameMs);
    connect(m_arrivalTimer, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const bool growing = std::any_of(m_arrivedAt.cbegin(), m_arrivedAt.cend(), [now](qint64 at) {
            return now - at <= Motion::duration(QStringLiteral("normal")) + kArrivalFrameMs;
        });
        m_arrivedAt.removeIf([now](const auto &entry) { return now - entry.value() > kArrivalMs; });
        if (m_arrivedAt.isEmpty())
            m_arrivalTimer->stop();
        if (growing && m_model->rowCount() <= kMaxRowsForGrowing)
            scheduleDelayedItemsLayout();
        viewport()->update();
    });
    setModel(m_model);
    setItemDelegate(new RailDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setResizeMode(QListView::Adjust);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    viewport()->setAutoFillBackground(false);
    setAccessibleName(core::L(QStringLiteral("rail.name")));
    connect(selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &index) {
        if (!m_quiet)
            announce(index, false);
    });
    // Clicking the row that is already chosen still means "show me that", e.g. after another section.
    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex &index) { announce(index, true); });
    // Right-click offers the same actions as the buttons for that snapshot, never something only
    // reachable this way (CLAUDE.md §3.6).
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const QModelIndex index = indexAt(position);
        const core::TimelineRow *entry = m_model->timelineRow(index.row());
        if (!entry)
            return;
        setCurrentIndex(index); // chooses it, which shows it
        emit rowMenuRequested(viewport()->mapToGlobal(position));
    });
    connect(&m_state, &core::RepositoryState::opened, this, [this] {
        m_loadedFor.clear();
        reload();
    });
    connect(&m_state, &core::RepositoryState::statusChanged, this, [this] {
        const core::RepoStatus &status = m_state.status();
        const QString key = status.versionName + QLatin1Char('|') + status.headCommit + QLatin1Char('|')
            + status.upstream + QLatin1Char('|') + QString::number(status.behindCount);
        if (key != m_loadedFor)
            reload();
        else
            refreshCounts();
    });
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, &RailTimeline::reload);
    connect(&Theme::instance(), &Theme::changed, viewport(), QOverload<>::of(&QWidget::update));
    reload();
}

void RailTimeline::setShowPutAside(bool show)
{
    m_showPutAside = show;
    refreshCounts();
}

void RailTimeline::refreshCounts()
{
    const core::RepoStatus &status = m_state.status();
    const int decide = int(std::count_if(status.files.cbegin(), status.files.cend(),
                                         [](const core::FileChange &file) { return file.kind == core::ChangeKind::Conflicted; }));
    // Keep what was chosen chosen across the rebuild.
    const QModelIndex current = currentIndex();
    const core::TimelineRow *entry = m_model->timelineRow(current.row());
    const QString keptRef = entry && entry->isKept ? entry->kept.ref : QString();
    const QString snapshotId = entry && !entry->isKept ? entry->snapshot.id : QString();
    const core::Snapshot *incoming = m_model->incomingSnapshot(current.row());
    const QString incomingId = incoming ? incoming->id : QString();
    const core::RailRow *currentRail = m_model->railRow(current.row());
    const QString runKey = currentRail && currentRail->kind == core::RailRow::Kind::IncomingSummary ? currentRail->runKey
                                                                                                    : QString();
    const bool wasCard = current.isValid() && current.row() == 0;
    // A search keeps the snapshots that match and drops kept work, which has no title to match.
    core::Timeline shown = m_history;
    int matches = 0;
    if (!m_filter.isEmpty()) {
        shown.incoming.clear();
        shown.rows.clear();
        shown.headRow = -1;
        for (int i = 0; i < m_history.rows.size(); ++i) {
            const core::TimelineRow &candidate = m_history.rows.at(i);
            if (candidate.isKept)
                continue;
            const core::Snapshot &snapshot = candidate.snapshot;
            if (!snapshot.subject.contains(m_filter, Qt::CaseInsensitive)
                && !snapshot.description.contains(m_filter, Qt::CaseInsensitive)
                && !snapshot.authorName.contains(m_filter, Qt::CaseInsensitive))
                continue;
            if (i == m_history.headRow)
                shown.headRow = int(shown.rows.size());
            shown.rows.append(candidate);
        }
    }
    for (const core::TimelineRow &row : std::as_const(shown.rows))
        matches += row.isKept ? 0 : 1;
    m_model->setContent(shown, int(status.shownFiles().size()), decide, m_showPutAside && m_filter.isEmpty(),
                        m_expandedIncoming, m_notes, m_collapsedNotes);
    emit matchCountChanged(matches);
    if (!incomingId.isEmpty())
        selectQuietly(m_model->rowForIncoming(incomingId));
    else if (!runKey.isEmpty())
        selectQuietly(m_model->rowForIncomingRun(runKey));
    else if (!keptRef.isEmpty())
        selectQuietly(m_model->rowForKept(keptRef));
    else if (!snapshotId.isEmpty())
        selectQuietly(m_model->rowForSnapshot(snapshotId));
    else if (wasCard)
        selectQuietly(0);
}

qreal RailTimeline::growAmount(const QString &snapshotId) const
{
    const auto at = m_arrivedAt.constFind(snapshotId);
    const int span = Motion::duration(QStringLiteral("normal"));
    if (at == m_arrivedAt.constEnd() || span <= 0 || m_model->rowCount() > kMaxRowsForGrowing)
        return 1.0;
    const qreal t = std::clamp(qreal(QDateTime::currentMSecsSinceEpoch() - *at) / span, 0.0, 1.0);
    return 1.0 - std::pow(1.0 - t, 3.0);
}

qreal RailTimeline::arrivalAmount(const QString &snapshotId) const
{
    const auto at = m_arrivedAt.constFind(snapshotId);
    if (at == m_arrivedAt.constEnd())
        return 0;
    const qreal gone = qreal(QDateTime::currentMSecsSinceEpoch() - *at) / kArrivalMs;
    return std::clamp(1.0 - gone, 0.0, 1.0);
}

void RailTimeline::noteArrivals()
{
    QSet<QString> now;
    for (const core::TimelineRow &row : std::as_const(m_history.rows)) {
        if (!row.isKept)
            now.insert(row.snapshot.id);
    }
    if (m_seenOnce && Motion::duration(QStringLiteral("slow")) > 0) {
        const qint64 at = QDateTime::currentMSecsSinceEpoch();
        for (const QString &id : std::as_const(now)) {
            if (!m_seen.contains(id))
                m_arrivedAt.insert(id, at);
        }
        if (!m_arrivedAt.isEmpty())
            m_arrivalTimer->start();
    }
    m_seen = now;
    m_seenOnce = true;
}

void RailTimeline::paintEvent(QPaintEvent *event)
{
    QListView::paintEvent(event);
    // A slow first load shows where the snapshots will be instead of a spinner (docs/ui/08 §7).
    if (!m_loading || m_seenOnce || m_loadingFor.elapsed() < kPlaceholderDelayMs || m_model->rowCount() > 1)
        return;
    QPainter painter(viewport());
    const int gap = themeSpace(QStringLiteral("sm"));
    const int height = Theme::instance().size(QStringLiteral("row.card"), 44);
    int top = m_model->rowCount() > 0 ? visualRect(m_model->index(m_model->rowCount() - 1, 0)).bottom() + gap : gap;
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.panel");
    style.radiusToken = QStringLiteral("sm");
    painter.setOpacity(0.5);
    for (int i = 0; i < kPlaceholderRows && top < viewport()->height(); ++i, top += height + gap)
        paintCard(painter, QRectF(laneIndent(), top, viewport()->width() - laneIndent(), height), style);
}

void RailTimeline::reload()
{
    if (!m_state.isOpen() || !m_state.hasStatus())
        return;
    if (m_loading) {
        m_reloadAgain = true;
        return;
    }
    m_loading = true;
    m_loadingFor.start();
    QTimer::singleShot(kPlaceholderDelayMs + 10, viewport(), QOverload<>::of(&QWidget::update));
    const core::RepoStatus &status = m_state.status();
    m_loadedFor = status.versionName + QLatin1Char('|') + status.headCommit + QLatin1Char('|') + status.upstream
        + QLatin1Char('|') + QString::number(status.behindCount);
    QPointer<RailTimeline> self(this);
    onFinished(this, m_backend.loadTimeline(false, [self](const core::Timeline &timeline) {
        if (self)
            self->m_history = timeline;
    }), [this, self] {
        m_loading = false;
        noteArrivals();
        refreshCounts();
        onFinished(this, m_backend.loadNotes([self](const core::NoteSources &sources) {
            if (!self)
                return;
            QList<core::Snapshot> snapshots;
            snapshots.reserve(self->m_history.rows.size());
            for (const core::TimelineRow &row : std::as_const(self->m_history.rows)) {
                if (!row.isKept)
                    snapshots.append(row.snapshot);
            }
            self->m_notes = core::groupNotes(sources.files, sources.addedIn, snapshots);
            self->m_state.setNotes(self->m_notes);
        }), [this] {
            refreshCounts();
            emit notesChanged();
        }, [](const core::UserFacingError &) {});
        if (m_reloadAgain) {
            m_reloadAgain = false;
            reload();
        }
    }, [this](const core::UserFacingError &) {
        m_loading = false;
        m_history = {};
        refreshCounts();
    });
}

void RailTimeline::announce(const QModelIndex &index, bool activated)
{
    const core::RailRow *rail = m_model->railRow(index.row());
    if (!rail)
        return;
    if (rail->kind == core::RailRow::Kind::ChangedFiles) {
        emit changedFilesChosen();
        return;
    }
    if (rail->kind == core::RailRow::Kind::IncomingSummary) {
        emit incomingRunChosen(incomingRun(rail->runKey));
        if (activated)
            toggleIncoming(rail->runKey);
        return;
    }
    if (const core::Snapshot *incoming = m_model->incomingSnapshot(index.row())) {
        emit incomingChosen(*incoming);
        return;
    }
    if (rail->kind == core::RailRow::Kind::Note) {
        emit noteChosen(rail->noteSnapshot, rail->noteIndex);
        return;
    }
    const core::TimelineRow *entry = m_model->timelineRow(index.row());
    if (!entry)
        return;
    if (entry->isKept)
        emit keptChosen(entry->kept);
    else
        emit snapshotChosen(entry->snapshot);
}

QList<core::Snapshot> RailTimeline::incomingRun(const QString &runKey) const
{
    for (int i = 0; i < m_model->rowCount(); ++i) {
        const core::RailRow *row = m_model->railRow(i);
        if (!row || row->kind != core::RailRow::Kind::IncomingSummary || row->runKey != runKey)
            continue;
        const QList<core::Snapshot> &incoming = m_history.incoming;
        for (int start = 0; start < incoming.size(); ++start) {
            if (incoming.at(start).id == runKey)
                return incoming.mid(start, row->runLength);
        }
    }
    return {};
}

void RailTimeline::toggleIncoming(const QString &runKey)
{
    if (!m_expandedIncoming.remove(runKey))
        m_expandedIncoming.insert(runKey);
    refreshCounts();
}

const core::TimelineRow *RailTimeline::snapshotWithNotes(const QModelIndex &index) const
{
    const core::RailRow *rail = m_model->railRow(index.row());
    if (!rail || rail->kind != core::RailRow::Kind::Snapshot || rail->noteCount == 0)
        return nullptr;
    return m_model->timelineRow(index.row());
}

QList<core::NotePerson> RailTimeline::people() const
{
    QList<core::NotePerson> people;
    QSet<QString> seen;
    for (const core::TimelineRow &row : std::as_const(m_history.rows)) {
        const QString &email = row.snapshot.authorEmail;
        if (row.isKept || email.isEmpty() || seen.contains(email))
            continue;
        seen.insert(email);
        people.append({row.snapshot.authorName, core::noteUserId(email)});
    }
    return people;
}

QList<NoteGroup> RailTimeline::noteGroups() const
{
    QList<NoteGroup> groups;
    for (const core::TimelineRow &row : m_history.rows) {
        if (row.isKept)
            continue;
        const auto notes = m_notes.constFind(row.snapshot.id);
        if (notes == m_notes.constEnd() || notes->isEmpty())
            continue;
        const int colorIndex = row.lane >= 0 && row.lane < m_history.lanes.size() ? m_history.lanes.at(row.lane).colorIndex : 0;
        groups.append({row.snapshot, TimelineDelegate::laneColor(colorIndex), *notes});
    }
    return groups;
}

void RailTimeline::toggleNotes(const QString &snapshotId)
{
    if (!m_collapsedNotes.remove(snapshotId))
        m_collapsedNotes.insert(snapshotId);
    refreshCounts();
}

void RailTimeline::mouseReleaseEvent(QMouseEvent *event)
{
    const QModelIndex index = indexAt(event->pos());
    if (event->button() == Qt::LeftButton) {
        if (const core::TimelineRow *entry = snapshotWithNotes(index);
            entry && RailDelegate::noteToggleRect(visualRect(index)).contains(event->pos())) {
            toggleNotes(entry->snapshot.id);
            event->accept();
            return;
        }
    }
    QListView::mouseReleaseEvent(event);
}

void RailTimeline::keyPressEvent(QKeyEvent *event)
{
    if (const core::TimelineRow *entry = snapshotWithNotes(currentIndex())) {
        const bool open = !m_collapsedNotes.contains(entry->snapshot.id);
        if ((event->key() == Qt::Key_Left && open) || (event->key() == Qt::Key_Right && !open)) {
            toggleNotes(entry->snapshot.id);
            event->accept();
            return;
        }
    }
    const core::RailRow *rail = m_model->railRow(currentIndex().row());
    if (rail && rail->kind == core::RailRow::Kind::IncomingSummary) {
        const int key = event->key();
        const bool toggle = key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space
            || (key == Qt::Key_Right && !rail->expanded) || (key == Qt::Key_Left && rail->expanded);
        if (toggle) {
            toggleIncoming(rail->runKey);
            event->accept();
            return;
        }
    }
    QListView::keyPressEvent(event);
}

void RailTimeline::selectQuietly(int row)
{
    m_quiet = true;
    if (row >= 0) {
        const QModelIndex index = m_model->index(row);
        setCurrentIndex(index);
        scrollTo(index);
    } else {
        clearSelection();
        setCurrentIndex({});
    }
    m_quiet = false;
}

void RailTimeline::selectChangedFiles()
{
    selectQuietly(0);
}

void RailTimeline::selectSnapshot(const QString &snapshotId)
{
    selectQuietly(m_model->rowForSnapshot(snapshotId));
}

void RailTimeline::selectKept(const QString &ref)
{
    selectQuietly(m_model->rowForKept(ref));
}

void RailTimeline::setFilter(const QString &text)
{
    m_filter = text.trimmed();
    refreshCounts();
}

void RailTimeline::clearChoice()
{
    selectQuietly(-1);
}

} // namespace gitease::ui
