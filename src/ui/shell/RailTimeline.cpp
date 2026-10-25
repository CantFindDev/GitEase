#include "ui/components/Skeleton.h"
#include "ui/theme/Motion.h"
#include "ui/TagLook.h"
#include "core/model/SnapshotTags.h"
#include "ui/components/HoverFader.h"
#include "ui/shell/RailTimeline.h"
#include "core/notes/NoteRefs.h"
#include "ui/components/NoteLinks.h"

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
#include "ui/widgets/TagPicker.h"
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

/// The height of a card's title line: the whole of a put-aside row.
int titleLineHeight()
{
    return Theme::instance().rowHeight(QStringLiteral("row.timeline"), themeFont(QStringLiteral("md")), themeSpace(QStringLiteral("sm")));
}

/// The height of a snapshot card's tags line, under its title.
int tagLineHeight()
{
    return int(tagChipSize(QStringLiteral("Ag"), themeFont(QStringLiteral("sm"))).height()) + themeSpace(QStringLiteral("sm"));
}

/// The full height of a put-aside row in the rail.
int snapshotRowHeight()
{
    return titleLineHeight() + Theme::instance().size(QStringLiteral("rowGap"), 2);
}

/// The height of the line a chosen card adds under its title: who saved it and when.
int authorLineHeight()
{
    return QFontMetrics(themeFont(QStringLiteral("sm"))).height() + themeSpace(QStringLiteral("xs"));
}

/// Whether the row at `index` is the chosen one, so its card opens up (docs/ui/04 §7).
bool isChosen(const QStyleOptionViewItem &option, const QModelIndex &index)
{
    const auto *view = qobject_cast<const QAbstractItemView *>(option.widget);
    return view && view->selectionModel() && view->selectionModel()->isSelected(index);
}

/// The full height of a snapshot row with tags: its title, then its tags.
int taggedRowHeight()
{
    return snapshotRowHeight() + tagLineHeight();
}

/// The side of the (+) that opens the tag picker.
int addButtonSide()
{
    return int(tagChipSize(QStringLiteral("Ag"), themeFont(QStringLiteral("sm"))).height());
}

/// A snapshot's date as a card shows it: the time today, "Yesterday", the day this year, else the month.
QString shortTime(const QDateTime &when, const QDateTime &now)
{
    const QLocale locale;
    if (when.date() == now.date())
        return locale.toString(when.time(), QLocale::ShortFormat);
    if (when.date() == now.date().addDays(-1))
        return core::L(QStringLiteral("historyRow.yesterday"));
    if (when.date().year() == now.date().year())
        return locale.toString(when.date(), QStringLiteral("d MMM"));
    return locale.toString(when.date(), QStringLiteral("MMM yyyy"));
}

/// The room at the right end of a card's title line for its date, which an untagged card's (+)
/// takes over under the mouse.
int dateSlotWidth(const QDateTime &when)
{
    return std::max(fittingWidth(themeFont(QStringLiteral("sm")), shortTime(when, QDateTime::currentDateTime())), addButtonSide());
}

/// How far the date pushes the other right-hand marks to the left.
int dateInset(const QDateTime &when)
{
    return dateSlotWidth(when) + themeSpace(QStringLiteral("xs"));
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

/// True when both histories list the same snapshots, kept work and online snapshots in the same order.
bool sameEntries(const core::Timeline &a, const core::Timeline &b)
{
    if (a.rows.size() != b.rows.size() || a.incoming.size() != b.incoming.size())
        return false;
    for (qsizetype i = 0; i < a.rows.size(); ++i) {
        const core::TimelineRow &left = a.rows.at(i);
        const core::TimelineRow &right = b.rows.at(i);
        if (left.isKept != right.isKept || left.snapshot.id != right.snapshot.id || left.kept.ref != right.kept.ref)
            return false;
    }
    for (qsizetype i = 0; i < a.incoming.size(); ++i) {
        if (a.incoming.at(i).id != b.incoming.at(i).id)
            return false;
    }
    return true;
}

/// What the rail's history depends on: it is loaded again when this changes. Every version's tip,
/// here and online, is part of it, so an upload marks its snapshots uploaded at once.
QString loadKey(const core::RepoStatus &status)
{
    return status.versionName + QLatin1Char('|') + status.headCommit + QLatin1Char('|') + status.upstream + QLatin1Char('|')
        + status.versionTips + QLatin1Char('|') + status.sharedCommit;
}

} // namespace

// ---- Model ----

void RailModel::setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside,
                           const core::NotesBySnapshot &notes, const QString &notesOpenFor)
{
    core::RailInput input;
    input.changedFileCount = changedFiles;
    input.toDecide = toDecide;
    input.history = history;
    input.showPutAside = showPutAside;
    input.incoming = history.incoming;
    input.notes = notes;
    input.notesOpenFor = notesOpenFor;
    QList<core::RailRow> rows = core::buildRail(input);
    const bool sameShape = rows == m_rows && sameEntries(history, m_history);
    if (!sameShape)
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
    m_rows = std::move(rows);
    if (!sameShape)
        endResetModel();
    else if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1));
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
    if (!row)
        return Qt::ItemIsEnabled;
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
                                  : core::L(QStringLiteral("rail.changed.none")))
            + (m_reservedByYou > 0 ? QStringLiteral(", ") + core::Ln(QStringLiteral("rail.changed.reservedByYou"), m_reservedByYou,
                                                                       {{QStringLiteral("count"), m_reservedByYou}})
                                   : QString());
    case core::RailRow::Kind::Note:
        if (const core::Note *written = note(row)) {
            QString text = core::L(QStringLiteral("rail.note.accessible"),
                                   {{QStringLiteral("author"), written->author},
                                    {QStringLiteral("time"), TimelineDelegate::friendlyTime(written->when, now)},
                                    {QStringLiteral("text"), core::readableNoteText(written->text)}});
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
    QString text = core::L(QStringLiteral("rail.row.snapshotName"), {{QStringLiteral("title"), core::SnapshotTags::shownTitle(entry->snapshot.subject)}})
        + QStringLiteral(", ")
        + core::L(QStringLiteral("rail.row.snapshotDescription"),
                  {{QStringLiteral("author"), entry->snapshot.authorName},
                   {QStringLiteral("time"), TimelineDelegate::friendlyTime(entry->snapshot.when, now)}});
    if (entry->notUploaded)
        text += QStringLiteral(", ") + core::L(QStringLiteral("rail.notUploaded"));
    if (rail->noteCount > 0) {
        text += QStringLiteral(", ") + core::Ln(QStringLiteral("rail.note.countHidden"),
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
        if (const core::RailRow *rail = railRow(index.row()); rail && rail->noteCount > 0 && !rail->notesOpen)
            tip += QLatin1Char('\n') + core::Ln(QStringLiteral("rail.note.countTip"), rail->noteCount,
                                                {{QStringLiteral("count"), rail->noteCount}});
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
    const core::TimelineRow *entry = model->timelineRow(index.row());
    const int full = entry ? cardRowHeight(*model, *entry, isChosen(option, index)) : snapshotRowHeight();
    const auto *view = qobject_cast<const RailTimeline *>(option.widget);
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
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside: {
        const auto *view = qobject_cast<const RailTimeline *>(option.widget);
        const core::TimelineRow *entry = model->timelineRow(index.row());
        const qreal grown = view && entry ? view->growAmount(entry->snapshot.id) : 1.0;
        if (grown < 1.0) {
            painter->setClipRect(option.rect);
            painter->setOpacity(grown);
            option.rect.setHeight(entry ? cardRowHeight(*model, *entry, option.state.testFlag(QStyle::State_Selected)) : snapshotRowHeight());
        }
        paintSnapshot(painter, option, *model, index.row());
        break;
    }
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
    style.fillToken = QStringLiteral("color.bg.card");
    style.hoverToken = QStringLiteral("color.bg.cardHover");
    style.outlined = true;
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

    // "10 files · 1 reserved by you", then "· 2 to decide" in the decision colour when there are some.
    const QFont small = themeFont(QStringLiteral("sm"));
    painter->setFont(small);
    const QFontMetrics smallMetrics(small);
    const int y = inner.top() + titleMetrics.height();
    QString count = changed           ? core::Ln(QStringLiteral("rail.changed.count"), model.changedFiles(),
                                                 {{QStringLiteral("count"), model.changedFiles()}})
        : model.waiting() ? core::L(QStringLiteral("rail.changed.looking"))
                          : core::L(QStringLiteral("rail.changed.none"));
    if (model.reservedByYou() > 0)
        count += QStringLiteral(" · ") + core::Ln(QStringLiteral("rail.changed.reservedByYou"), model.reservedByYou(),
                                                  {{QStringLiteral("count"), model.reservedByYou()}});
    painter->setPen(theme.color(QStringLiteral("color.text.muted")));
    painter->drawText(QRect(textLeft, y, inner.right() - textLeft, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                      smallMetrics.elidedText(count, Qt::ElideRight, inner.right() - textLeft));
    const int after = textLeft + smallMetrics.horizontalAdvance(count);
    if (model.toDecide() > 0 && after < inner.right()) {
        const QString decide = QStringLiteral(" · ") + core::Ln(QStringLiteral("rail.changed.toDecide"), model.toDecide(),
                                                                {{QStringLiteral("count"), model.toDecide()}});
        painter->setPen(theme.color(QStringLiteral("color.state.conflict")));
        painter->drawText(QRect(after, y, inner.right() - after, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(decide, Qt::ElideRight, inner.right() - after));
    }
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
    const int nodeY = rect.top() + titleLineHeight() / 2;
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
        paintNodeGlyph(*painter, QPointF(laneX, nodeY), node, laneColor, token("color.bg.base"), entry->notUploaded, here);
    }

    // The card.
    const QRect card(rect.left() + indent, rect.top(), rect.width() - indent, rect.height());
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.card");
    style.hoverToken = QStringLiteral("color.bg.cardHover");
    style.outlined = true;
    style.radiusToken = QStringLiteral("sm");
    if (const auto *view = qobject_cast<const RailTimeline *>(option.widget); view && !kept)
        style.arrival = view->arrivalAmount(entry->snapshot.id);
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    paintCard(*painter, card, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    QRect text(card.left() + padding, card.top(), card.width() - 2 * padding, titleLineHeight());

    // Right-hand marks, right to left: "not uploaded yet", the notes count, then the chips
    // ("you are here", "from ada-edits"). A missing mark leaves no gap.
    const QFont small = themeFont(QStringLiteral("sm"));
    const bool notUploaded = !kept && entry->notUploaded;
    const QList<core::TagDefinition> tags = kept ? QList<core::TagDefinition>() : model.tagsOn(entry->snapshot.id);
    const bool untagged = !kept && tags.isEmpty();
    // The (+) shows only under the mouse or on the chosen card; the rest of the time an untagged
    // card's title line ends in its date there (docs/ui/04 §7).
    const bool showAdd = style.hoverAmount > 0.5 || style.selected;
    if (!kept) {
        const int width = dateSlotWidth(entry->snapshot.when);
        const QRect slot(text.right() + 1 - width, text.top(), width, text.height());
        if (!(untagged && showAdd && !style.selected)) {
            painter->setFont(small);
            painter->setPen(token("color.text.muted"));
            painter->drawText(slot, Qt::AlignRight | Qt::AlignVCenter,
                              shortTime(entry->snapshot.when, QDateTime::currentDateTime()));
        }
        text.setRight(slot.left() - themeSpace(QStringLiteral("xs")));
    }
    if (notUploaded) {
        const int icon = theme.size(QStringLiteral("glyph"), 12);
        const QRect slot = uploadMarkRect(option.rect, entry->snapshot.when);
        painter->drawPixmap(QRect(slot.right() + 1 - icon, slot.center().y() - icon / 2, icon, icon),
                            Icons::instance().pixmap(QStringLiteral("publish"), icon, QStringLiteral("color.text.muted")));
        text.setRight(slot.left() - themeSpace(QStringLiteral("xs")));
    }
    if (!kept && rail->noteCount > 0) {
        // The note mark and how many; clicking it opens them in Notes, on their own (docs/06).
        const QRect toggle = noteToggleRect(option.rect, entry->snapshot.when, notUploaded);
        const int glyph = theme.size(QStringLiteral("glyph"), 12);
        painter->drawPixmap(QRect(toggle.left(), toggle.center().y() - glyph / 2, glyph, glyph),
                            Icons::instance().pixmap(QStringLiteral("note"), glyph, QStringLiteral("color.state.note")));
        painter->setFont(small);
        painter->setPen(token("color.text.muted"));
        painter->drawText(toggle.adjusted(glyph + themeSpace(QStringLiteral("xs")), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                          QString::number(rail->noteCount));
        text.setRight(toggle.left() - themeSpace(QStringLiteral("xs")));
    }
    QStringList chips;
    if (!kept && !entry->cameFrom.isEmpty())
        chips << core::L(QStringLiteral("rail.fromVersion"), {{QStringLiteral("version"), entry->cameFrom}});
    if (here)
        chips << core::L(QStringLiteral("rail.youAreHere"));
    const ChipStyle hereStyle = style.selected ? ChipStyle::Strong : ChipStyle::Accent;
    for (int i = int(chips.size()) - 1; i >= 0; --i) {
        const bool accent = here && i == chips.size() - 1;
        const ChipStyle chipStyle = accent ? hereStyle : ChipStyle::Version;
        const QSizeF size = chipSize(chips[i], small, chipStyle);
        if (text.width() - size.width() < 80)
            break;
        const QRectF at(text.right() - size.width(), text.center().y() - size.height() / 2, size.width(), size.height());
        paintChip(*painter, at, chips[i], small, chipStyle, accent ? QColor() : TimelineDelegate::laneColor(entry->cameFromColor));
        text.setRight(int(at.left()) - 4);
    }

    // Who saved it: their picture leads the title; the name is in the tooltip.
    if (!kept) {
        const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
        paintAvatar(*painter, QRectF(text.left(), text.center().y() - avatar / 2.0, avatar, avatar),
                    entry->snapshot.authorName, entry->snapshot.authorEmail);
        text.setLeft(text.left() + avatar + themeSpace(QStringLiteral("sm")));
    }

    const core::TaggedTitle tagged = core::SnapshotTags::parse(entry->snapshot.subject);
    QFont titleFont = themeFont(QStringLiteral("md"));
    const QFontMetrics metrics(titleFont);
    painter->setFont(titleFont);
    if (const core::SnapshotTag *tag = kept ? nullptr : core::SnapshotTags::find(tagged.tag)) {
        const QString word = TagLook::name(*tag) + QStringLiteral(": ");
        const int wordWidth = std::min(fittingWidth(titleFont, word), text.width() / 2);
        painter->setPen(TagLook::color(*tag));
        painter->drawText(QRect(text.left(), text.top(), wordWidth, text.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(word, Qt::ElideRight, wordWidth));
        text.setLeft(text.left() + wordWidth);
    }
    const QString corrected = kept ? QString() : model.correction(entry->snapshot.id);
    const QString title = kept ? KeptWorkText::title(entry->kept) : (corrected.isEmpty() ? tagged.title : corrected);
    painter->setPen(kept ? laneColor : token("color.text.primary"));
    painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(title, Qt::ElideRight, text.width()));
    if (kept)
        return;

    // Chosen, the card opens up as it used to be: who saved it and exactly when, then the tags.
    const bool expanded = style.selected;
    if (expanded) {
        const QRect tagLine = tagLineRect(option.rect, true);
        const QRect line(tagLine.left(), tagLine.top() - authorLineHeight(), tagLine.width(), authorLineHeight());
        QFont nameFont = small;
        nameFont.setBold(true);
        const QString name = entry->snapshot.authorName;
        const int nameWidth = std::min(fittingWidth(nameFont, name), line.width() / 2);
        painter->setFont(nameFont);
        painter->setPen(token("color.text.primary"));
        painter->drawText(QRect(line.left(), line.top(), nameWidth, line.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(nameFont).elidedText(name, Qt::ElideRight, nameWidth));
        const int timeLeft = line.left() + nameWidth + themeSpace(QStringLiteral("sm"));
        painter->setFont(small);
        painter->setPen(token("color.text.muted"));
        painter->drawText(QRect(timeLeft, line.top(), line.right() - timeLeft, line.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(small).elidedText(TimelineDelegate::friendlyTime(entry->snapshot.when, QDateTime::currentDateTime()),
                                                         Qt::ElideRight, line.right() - timeLeft));
    }
    const QRect add = addButtonRect(option.rect, tags, expanded);
    qreal x = tagLineRect(option.rect, expanded).left();
    for (const core::TagDefinition &tag : tags) {
        const QSizeF size = tagChipSize(tag.name, small);
        if (x + size.width() > add.left())
            break;
        paintTagChip(*painter, QRectF(x, add.top(), size.width(), size.height()), tag.name, small, TagLook::resolve(tag.color));
        x += size.width() + themeSpace(QStringLiteral("xs"));
    }
    if (showAdd)
        paintAddCircle(*painter, add, style.hoverAmount > 0.5 || style.selected);
}

int RailDelegate::cardRowHeight(const RailModel &model, const core::TimelineRow &entry, bool expanded)
{
    if (entry.isKept)
        return snapshotRowHeight();
    if (expanded)
        return taggedRowHeight() + authorLineHeight(); // the tag line stays, so the (+) has its place
    return model.tagsOn(entry.snapshot.id).isEmpty() ? snapshotRowHeight() : taggedRowHeight();
}

QRect RailDelegate::tagsAreaRect(const QRect &rowRect, const QList<core::TagDefinition> &tags, bool expanded)
{
    const QRect add = addButtonRect(rowRect, tags, expanded);
    if (tags.isEmpty() && !expanded) {
        const int reach = themeSpace(QStringLiteral("xs"));
        return {add.left() - reach, rowRect.top(), add.width() + 2 * reach, titleLineHeight()};
    }
    const int left = tagLineRect(rowRect, expanded).left();
    return {left, add.top(), add.right() + 1 - left, add.height()};
}

QRect RailDelegate::addButtonRect(const QRect &rowRect, const QList<core::TagDefinition> &tags, bool expanded)
{
    const QFont small = themeFont(QStringLiteral("sm"));
    const int plus = addButtonSide();
    if (tags.isEmpty() && !expanded) {
        const int right = rowRect.right() - themeSpace(QStringLiteral("sm"));
        return {right - plus + 1, rowRect.top() + (titleLineHeight() - plus) / 2, plus, plus};
    }
    const QRect line = tagLineRect(rowRect, expanded);
    const int room = line.right() - plus;
    int x = line.left();
    for (const core::TagDefinition &tag : tags) {
        const int width = int(std::ceil(tagChipSize(tag.name, small).width()));
        if (x + width > room)
            break;
        x += width + themeSpace(QStringLiteral("xs"));
    }
    return {x, line.top() + (line.height() - plus) / 2, plus, plus};
}

QList<core::TagDefinition> RailModel::tagsOn(const QString &snapshotId) const
{
    QList<core::TagDefinition> tags;
    for (const QString &id : m_tagSets.value(snapshotId)) {
        for (const core::TagDefinition &tag : m_tagDefinitions) {
            if (tag.id == id)
                tags.append(tag);
        }
    }
    return tags;
}

QRect RailDelegate::tagLineRect(const QRect &rowRect, bool expanded)
{
    const int padding = themeSpace(QStringLiteral("sm"));
    // Under the title, past the author's picture.
    const int left = rowRect.left() + laneIndent() + padding + Theme::instance().size(QStringLiteral("avatar.sm"), 20) + padding;
    const int top = rowRect.top() + titleLineHeight() - padding / 2 + (expanded ? authorLineHeight() : 0);
    return {left, top, rowRect.right() - padding - left, tagLineHeight()};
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

QRect RailDelegate::uploadMarkRect(const QRect &rowRect, const QDateTime &when)
{
    const Theme &theme = Theme::instance();
    const QRect rect = rowRect.adjusted(0, 0, 0, -theme.size(QStringLiteral("rowGap"), 2));
    const int width = theme.size(QStringLiteral("glyph"), 12);
    return {rect.right() - themeSpace(QStringLiteral("sm")) - dateInset(when) - width + 1, rect.top(), width, titleLineHeight()};
}

QRect RailDelegate::noteToggleRect(const QRect &rowRect, const QDateTime &when, bool notUploaded)
{
    const Theme &theme = Theme::instance();
    const QRect rect = rowRect.adjusted(0, 0, 0, -theme.size(QStringLiteral("rowGap"), 2));
    const int width = theme.size(QStringLiteral("glyph"), 12) + themeSpace(QStringLiteral("xs"))
        + QFontMetrics(themeFont(QStringLiteral("sm"))).horizontalAdvance(QStringLiteral("99"));
    const int right = notUploaded ? uploadMarkRect(rowRect, when).left() - themeSpace(QStringLiteral("xs")) - 1
                                  : rect.right() - themeSpace(QStringLiteral("sm")) - dateInset(when);
    return {right - width, rect.top(), width, titleLineHeight()};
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

    const core::RailRow *rail = model.railRow(row);
    const qreal faded = theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55);
    QPen lane(laneColor, theme.size(QStringLiteral("lane.width"), 2), Qt::DashLine);
    painter->setPen(lane);
    const int top = rail && rail->firstInRun ? nodeY : option.rect.top();
    const int bottom = rail && rail->lastInRun ? nodeY : option.rect.bottom() + 1;
    if (bottom > top)
        painter->drawLine(QPointF(laneX, top), QPointF(laneX, bottom));
    const int icon = theme.size(QStringLiteral("glyph"), 12) + 2;
    painter->setPen(Qt::NoPen);
    painter->setBrush(token("color.bg.base"));
    painter->drawEllipse(QRectF(laneX - icon / 2.0 - 2, nodeY - icon / 2.0 - 2, icon + 4, icon + 4));
    painter->drawPixmap(QRect(laneX - icon / 2, nodeY - icon / 2, icon, icon),
                        Icons::instance().pixmap(QStringLiteral("get"), icon, laneColor));

    const QRect card(rect.left() + indent, rect.top(), rect.width() - indent, rect.height());
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.card");
    style.hoverToken = QStringLiteral("color.bg.cardHover");
    style.outlined = true;
    style.radiusToken = QStringLiteral("sm");
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hoverAmount = HoverFader::amount(option);
    painter->save();
    painter->setOpacity(style.selected ? 1.0 : faded);
    paintCard(*painter, card, style);
    painter->restore();
    const qreal radius = theme.radius(QStringLiteral("sm"));
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(token("color.text.muted"), 1, Qt::DashLine));
    painter->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    QRect text = card.adjusted(padding, 0, -padding, 0);
    // The same picture and date as a snapshot card, faded like the rest of it.
    painter->save();
    painter->setOpacity(faded);
    const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
    paintAvatar(*painter, QRectF(text.left(), text.center().y() - avatar / 2.0, avatar, avatar), snapshot->authorName,
                snapshot->authorEmail);
    painter->restore();
    text.setLeft(text.left() + avatar + padding);
    const QFont small = themeFont(QStringLiteral("sm"));
    painter->setFont(small);
    painter->setPen(token("color.text.muted"));
    painter->drawText(text, Qt::AlignRight | Qt::AlignVCenter, shortTime(snapshot->when, QDateTime::currentDateTime()));
    text.setRight(text.right() - dateInset(snapshot->when));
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
    setViewportMargins(0, 0, themeSpace(QStringLiteral("xs")), 0);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    viewport()->setAutoFillBackground(false);
    setAccessibleName(core::L(QStringLiteral("rail.name")));
    // The chosen card opens up and the one before closes, so the rows are measured again.
    connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { scheduleDelayedItemsLayout(); });
    connect(selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &index) {
        if (!m_quiet)
            announce(index);
    });
    // Clicking the row that is already chosen still means "show me that", e.g. after another section.
    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex &index) { announce(index); });
    // Right-click offers the same actions as the buttons for that snapshot, never something only
    // reachable this way (CLAUDE.md §3.6).
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const QModelIndex index = indexAt(position);
        const core::RailRow *rail = m_model->railRow(index.row());
        if (!rail)
            return;
        const QPoint where = viewport()->mapToGlobal(position);
        if (rail->kind == core::RailRow::Kind::ChangedFiles || rail->kind == core::RailRow::Kind::IncomingSnapshot) {
            setCurrentIndex(index);
            if (rail->kind == core::RailRow::Kind::ChangedFiles)
                emit changedFilesMenuRequested(where);
            else
                emit incomingMenuRequested(where);
            return;
        }
        if (!m_model->timelineRow(index.row()))
            return;
        setCurrentIndex(index); // chooses it, which shows it
        emit rowMenuRequested(where);
    });
    connect(&m_state, &core::RepositoryState::opened, this, [this] {
        m_loadedFor.clear();
        refreshCounts();
        reload();
    });
    connect(&m_state, &core::RepositoryState::statusChanged, this, [this] {
        refreshCounts();
        if (loadKey(m_state.status()) != m_loadedFor)
            reload();
    });
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, &RailTimeline::reload);
    connect(&m_state, &core::RepositoryState::locksChanged, this, &RailTimeline::refreshCounts);
    connect(&m_state, &core::RepositoryState::tagsChanged, this, &RailTimeline::refreshCounts);
    connect(&m_state, &core::RepositoryState::tagListsChanged, this, &RailTimeline::refreshCounts);
    connect(&m_state, &core::RepositoryState::tagListsChanged, viewport(), QOverload<>::of(&QWidget::update));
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
    m_model->setWaiting(!m_state.hasStatus());
    m_model->setReservedByYou(int(std::count_if(m_state.locks().cbegin(), m_state.locks().cend(),
                                                [](const core::FileLock &lock) { return lock.mine; })));
    m_model->setCorrections(m_state.corrections());
    m_model->setTags(m_state.tagSets(), m_state.tagDefinitions());
    m_model->setContent(shown, int(status.shownFiles().size()), decide, m_showPutAside && m_filter.isEmpty(),
                        m_notes, QString()); // notes open in Notes, not under their snapshot
    emit matchCountChanged(matches);
    if (!incomingId.isEmpty())
        selectQuietly(m_model->rowForIncoming(incomingId));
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

void RailTimeline::noteMentions()
{
    QSet<QString> now;
    QList<core::Note> fresh;
    for (const QList<core::Note> &notes : std::as_const(m_notes)) {
        for (const core::Note &note : notes) {
            const QString key = note.notePath + QLatin1Char('#') + note.entryId;
            now.insert(key);
            if (m_mentionsSeenOnce && !m_mentionsSeen.contains(key) && NoteCard::tagsMe(note))
                fresh.append(note);
        }
    }
    m_mentionsSeen = now;
    m_mentionsSeenOnce = true;
    for (const core::Note &note : std::as_const(fresh))
        emit mentionedYou(note);
}

void RailTimeline::noteArrivals()
{
    QSet<QString> incomingNow;
    QStringList arrivedBy;
    for (const core::Snapshot &snapshot : std::as_const(m_history.incoming)) {
        incomingNow.insert(snapshot.id);
        if (m_incomingSeenOnce && !m_incomingSeen.contains(snapshot.id) && !arrivedBy.contains(snapshot.authorEmail))
            arrivedBy.append(snapshot.authorEmail);
    }
    m_incomingSeen = incomingNow;
    m_incomingSeenOnce = true;
    if (!arrivedBy.isEmpty())
        emit teammateWorkArrived(arrivedBy);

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
    style.fillToken = QStringLiteral("color.bg.card");
    style.hoverToken = QStringLiteral("color.bg.cardHover");
    style.outlined = true;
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
    m_loadedFor = loadKey(status);
    const QString loading = status.isVisiting() ? QString() : status.versionName;
    QPointer<RailTimeline> self(this);
    onFinished(this, m_backend.loadTimeline(false, [self](const core::Timeline &timeline) {
        if (self)
            self->m_history = timeline;
    }), [this, self, loading] {
        m_loading = false;
        if (!m_switchTarget.isEmpty() && loading == m_switchTarget)
            endSwitch();
        noteArrivals();
        refreshCounts();
        onFinished(this, m_backend.loadNotes([self](const core::NoteSources &sources) {
            if (!self)
                return;
            QList<core::Snapshot> snapshots;
            snapshots.reserve(self->m_history.rows.size());
            QList<std::pair<QString, QString>> people;
            for (const core::TimelineRow &row : std::as_const(self->m_history.rows)) {
                if (!row.isKept) {
                    snapshots.append(row.snapshot);
                    people.emplaceBack(row.snapshot.authorName, row.snapshot.authorEmail);
                }
            }
            NoteCard::rememberPeople(people); // "@Ada Moreno" drawn as one tag in Ada's colour
            self->m_notes = core::groupNotes(sources.files, sources.addedIn, snapshots);
            self->m_state.setCorrections(core::takeCorrections(self->m_notes));
            self->m_state.setTagSets(core::takeTagSets(self->m_notes));
            self->noteMentions();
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

void RailTimeline::beginSwitch(const QString &version)
{
    if (!m_switchCover)
        m_switchCover = Skeleton::covering(Skeleton::Shape::Snapshots, viewport());
    m_switchTarget = version;
    m_switchCover->start(core::L(QStringLiteral("project.loadingVersion"), {{QStringLiteral("version"), version}}));
}

void RailTimeline::endSwitch()
{
    m_switchTarget.clear();
    if (m_switchCover)
        m_switchCover->stop();
}

void RailTimeline::announce(const QModelIndex &index)
{
    const core::RailRow *rail = m_model->railRow(index.row());
    if (!rail)
        return;
    if (rail->kind == core::RailRow::Kind::ChangedFiles) {
        emit changedFilesChosen();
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

const core::TimelineRow *RailTimeline::snapshotWithNotes(const QModelIndex &index) const
{
    const core::RailRow *rail = m_model->railRow(index.row());
    if (!rail || rail->kind != core::RailRow::Kind::Snapshot || rail->noteCount == 0)
        return nullptr;
    return m_model->timelineRow(index.row());
}

core::Snapshot RailTimeline::latestSnapshot() const
{
    for (const core::TimelineRow &row : m_history.rows) {
        if (!row.isKept && !core::isNoteSnapshot(row.snapshot))
            return row.snapshot;
    }
    return {};
}

int RailTimeline::snapshotPlace(const QString &snapshotId) const
{
    int place = 0;
    for (const core::TimelineRow &row : m_history.rows) {
        if (row.isKept || core::isNoteSnapshot(row.snapshot) || row.notGotYet)
            continue;
        if (row.snapshot.id == snapshotId)
            return place;
        ++place;
    }
    return -1;
}

QString RailTimeline::snapshotAtPlace(int place) const
{
    int at = 0;
    for (const core::TimelineRow &row : m_history.rows) {
        if (row.isKept || core::isNoteSnapshot(row.snapshot) || row.notGotYet)
            continue;
        if (at == place)
            return row.snapshot.id;
        ++at;
    }
    return {};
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

void RailTimeline::mouseReleaseEvent(QMouseEvent *event)
{
    const QModelIndex index = indexAt(event->pos());
    if (event->button() == Qt::LeftButton) {
        if (const core::Note *note = m_model->note(index.row())) {
            const Theme &theme = Theme::instance();
            const QRect row = visualRect(index);
            const int indent = laneIndent() + theme.size(QStringLiteral("note.indent"), 24);
            const QRect card(row.left() + indent, row.top(), row.width() - indent, row.height() - theme.size(QStringLiteral("rowGap"), 2));
            if (const QString path = NoteCard::fileRefAt(card, *note, NoteCard::compact(), event->pos()); !path.isEmpty()) {
                NoteLinks::instance().activate(this, path, note->snapshotId);
                event->accept();
                return;
            }
        }
        const core::RailRow *rail = m_model->railRow(index.row());
        const core::TimelineRow *shown = m_model->timelineRow(index.row());
        if (rail && rail->kind == core::RailRow::Kind::Snapshot && shown && !shown->isKept
            && RailDelegate::tagsAreaRect(visualRect(index), m_model->tagsOn(shown->snapshot.id), selectionModel()->isSelected(index))
                   .contains(event->pos())) {
            const core::Snapshot snapshot = shown->snapshot;
            const QRect line = RailDelegate::addButtonRect(visualRect(index), m_model->tagsOn(snapshot.id), selectionModel()->isSelected(index));
            pickSnapshotTags(this, QRect(viewport()->mapToGlobal(line.topLeft()), line.size()), m_backend, m_state, snapshot);
            event->accept();
            return;
        }
        if (const core::TimelineRow *entry = snapshotWithNotes(index);
            entry && RailDelegate::noteToggleRect(visualRect(index), entry->snapshot.when, entry->notUploaded)
                         .contains(event->pos())) {
            emit notesRequested(entry->snapshot.id);
            event->accept();
            return;
        }
    }
    QListView::mouseReleaseEvent(event);
}

void RailTimeline::keyPressEvent(QKeyEvent *event)
{
    if (const core::TimelineRow *entry = snapshotWithNotes(currentIndex()); entry && event->key() == Qt::Key_Right) {
        emit notesRequested(entry->snapshot.id);
        event->accept();
        return;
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
