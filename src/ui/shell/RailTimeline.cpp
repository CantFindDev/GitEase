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
#include "ui/widgets/TimelineDelegate.h"

#include <QPainter>
#include <QPainterPath>
#include <QLocale>
#include <QPointer>

#include <algorithm>

namespace gitease::ui {
namespace {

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

void RailModel::setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside)
{
    beginResetModel();
    m_history = history;
    m_changedFiles = changedFiles;
    m_toDecide = toDecide;
    core::RailInput input;
    input.changedFileCount = changedFiles;
    input.toDecide = toDecide;
    input.history = history;
    input.showPutAside = showPutAside;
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
        const core::TimelineRow *entry = timelineRow(index.row());
        if (!entry || entry->isKept)
            return accessibleText(index.row());
        // The whole title, what else was written, who and when: what the card had to shorten.
        QString tip = entry->snapshot.subject;
        const QString rest = entry->snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
        if (!rest.isEmpty())
            tip += QLatin1Char('\n') + rest.section(QLatin1Char('\n'), 0, 0);
        tip += QLatin1Char('\n') + core::L(QStringLiteral("history.savedByPersonSnapshot"),
                                          {{QStringLiteral("person"), entry->snapshot.authorName},
                                           {QStringLiteral("snapshot"), QLocale().toString(entry->snapshot.when, QLocale::LongFormat)}});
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
        return {width, theme.rowHeight(QStringLiteral("row.authorHeader"), themeFont(QStringLiteral("md")),
                                       themeSpace(QStringLiteral("xs")))
                           + themeSpace(QStringLiteral("xs"))};
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside:
        break;
    }
    return {width, theme.rowHeight(QStringLiteral("row.timeline"), themeFont(QStringLiteral("md")),
                                   themeSpace(QStringLiteral("sm")))
                       + theme.size(QStringLiteral("rowGap"), 2)};
}

void RailDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = qobject_cast<const RailModel *>(index.model());
    const core::RailRow *row = model ? model->railRow(index.row()) : nullptr;
    if (!row)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    switch (row->kind) {
    case core::RailRow::Kind::ChangedFiles:
        paintChangedFiles(painter, option, *model);
        break;
    case core::RailRow::Kind::AuthorHeader:
        paintAuthor(painter, option, *row);
        break;
    case core::RailRow::Kind::Snapshot:
    case core::RailRow::Kind::PutAside:
        paintSnapshot(painter, option, *model, index.row());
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
    style.hovered = option.state.testFlag(QStyle::State_MouseOver);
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
    const int nameWidth = std::min(nameMetrics.horizontalAdvance(row.author), rect.right() - left - timeWidth - 8);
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
        const int bottom = rail->lastInRun ? nodeY : option.rect.bottom() + 1;
        if (bottom > top)
            painter->drawLine(QPointF(laneX, top), QPointF(laneX, bottom));
    }

    // The node: its shape carries the meaning, so colour is never the only cue (docs/ui/04 §7).
    const qreal node = theme.size(QStringLiteral("lane.node"), 9);
    const int headRow = model.history().headRow;
    const bool here = !kept && rail->timelineRow == headRow;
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
    style.selected = option.state.testFlag(QStyle::State_Selected);
    style.hovered = option.state.testFlag(QStyle::State_MouseOver);
    paintCard(*painter, card, style);
    if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange))
        paintFocusRing(*painter, card, theme.radius(QStringLiteral("sm")));

    const int padding = themeSpace(QStringLiteral("sm"));
    QRect text = card.adjusted(padding, 0, -padding, 0);

    // Right-hand marks: "not uploaded yet", "you are here", "from ada-edits".
    const QFont small = themeFont(QStringLiteral("sm"));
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

// ---- The list ----

RailTimeline::RailTimeline(core::IGitBackend &backend, QWidget *parent)
    : QListView(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_model(new RailModel(this))
{
    setModel(m_model);
    setItemDelegate(new RailDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    viewport()->setAutoFillBackground(false);
    setAccessibleName(core::L(QStringLiteral("rail.name")));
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
        const QString key = status.versionName + QLatin1Char('|') + status.headCommit;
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
    const bool wasCard = current.isValid() && current.row() == 0;
    // A search keeps the snapshots that match and drops kept work, which has no title to match.
    core::Timeline shown = m_history;
    int matches = 0;
    if (!m_filter.isEmpty()) {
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
    m_model->setContent(shown, int(status.files.size()), decide, m_showPutAside && m_filter.isEmpty());
    emit matchCountChanged(matches);
    if (!keptRef.isEmpty())
        selectQuietly(m_model->rowForKept(keptRef));
    else if (!snapshotId.isEmpty())
        selectQuietly(m_model->rowForSnapshot(snapshotId));
    else if (wasCard)
        selectQuietly(0);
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
    const core::RepoStatus &status = m_state.status();
    m_loadedFor = status.versionName + QLatin1Char('|') + status.headCommit;
    QPointer<RailTimeline> self(this);
    onFinished(this, m_backend.loadTimeline(false, [self](const core::Timeline &timeline) {
        if (self)
            self->m_history = timeline;
    }), [this] {
        m_loading = false;
        refreshCounts();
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

void RailTimeline::announce(const QModelIndex &index)
{
    const core::RailRow *rail = m_model->railRow(index.row());
    if (!rail)
        return;
    if (rail->kind == core::RailRow::Kind::ChangedFiles) {
        emit changedFilesChosen();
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
