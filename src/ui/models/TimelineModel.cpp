#include "ui/models/TimelineModel.h"
#include "core/model/SnapshotTags.h"

#include "ui/KeptWorkText.h"

namespace gitease::ui {

TimelineModel::TimelineModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void TimelineModel::setFilter(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed == m_filter)
        return;
    beginResetModel();
    m_filter = trimmed;
    rebuildVisible();
    endResetModel();
}

void TimelineModel::rebuildVisible()
{
    m_visible.clear();
    m_visible.reserve(int(m_timeline.rows.size()));
    for (int i = 0; i < m_timeline.rows.size(); ++i) {
        const core::TimelineRow &row = m_timeline.rows[i];
        if (m_filter.isEmpty()) {
            m_visible.append(i);
            continue;
        }
        // What a person would search for: the words on the card and who wrote them.
        const bool matches = row.isKept
            ? KeptWorkText::title(row.kept).contains(m_filter, Qt::CaseInsensitive)
                  || KeptWorkText::reason(row.kept).contains(m_filter, Qt::CaseInsensitive)
            : row.snapshot.subject.contains(m_filter, Qt::CaseInsensitive)
                  || row.snapshot.description.contains(m_filter, Qt::CaseInsensitive)
                  || row.snapshot.authorName.contains(m_filter, Qt::CaseInsensitive);
        if (matches)
            m_visible.append(i);
    }
}

int TimelineModel::sourceRow(int viewRow) const
{
    return viewRow >= 0 && viewRow < m_visible.size() ? m_visible.at(viewRow) : -1;
}

void TimelineModel::setTimeline(core::Timeline timeline)
{
    beginResetModel();
    m_timeline = std::move(timeline);
    m_arrowsByRow.clear();
    m_tipsByRow.clear();
    for (int i = 0; i < m_timeline.arrows.size(); ++i)
        m_arrowsByRow[m_timeline.arrows[i].row].append(i);
    for (int i = 0; i < m_timeline.lanes.size(); ++i) {
        const core::TimelineLane &lane = m_timeline.lanes[i];
        if (lane.fromVersion && lane.tipRow >= 0)
            m_tipsByRow[lane.tipRow].append(i);
    }
    rebuildVisible();
    endResetModel();
}

const core::TimelineRow *TimelineModel::rowAt(int row) const
{
    const int source = sourceRow(row);
    return source >= 0 ? &m_timeline.rows[source] : nullptr;
}

QList<int> TimelineModel::arrowsAt(int row) const
{
    return m_arrowsByRow.value(sourceRow(row));
}

QList<int> TimelineModel::tipLanesAt(int row) const
{
    return m_tipsByRow.value(sourceRow(row));
}

bool TimelineModel::startsNewDay(int row) const
{
    if (row <= 0)
        return true;
    // The row above on screen, which with a search typed in is not the row above in the timeline.
    const int source = sourceRow(row);
    const int previous = sourceRow(row - 1);
    if (source < 0 || previous < 0)
        return true;
    return m_timeline.rows[source].snapshot.when.date() != m_timeline.rows[previous].snapshot.when.date();
}

int TimelineModel::rowForSnapshot(const QString &id) const
{
    for (int view = 0; view < m_visible.size(); ++view) {
        if (m_timeline.rows[m_visible.at(view)].snapshot.id == id)
            return view;
    }
    return -1;
}

int TimelineModel::rowForKept(const QString &ref) const
{
    for (int view = 0; view < m_visible.size(); ++view) {
        const core::TimelineRow &row = m_timeline.rows[m_visible.at(view)];
        if (row.isKept && row.kept.ref == ref)
            return view;
    }
    return -1;
}

int TimelineModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_visible.size());
}

QVariant TimelineModel::data(const QModelIndex &index, int role) const
{
    const core::TimelineRow *row = rowAt(index.row());
    if (!row || index.parent().isValid())
        return {};
    switch (role) {
    case Qt::DisplayRole:
        return row->isKept ? KeptWorkText::title(row->kept) : titleOf(row->snapshot);
    case Qt::ToolTipRole:
        if (row->isKept)
            return KeptWorkText::title(row->kept) + QLatin1Char('\n') + KeptWorkText::reason(row->kept);
        return QStringLiteral("%1\n\n%2 <%3>").arg(row->snapshot.description, row->snapshot.authorName,
                                                  row->snapshot.authorEmail);
    case SnapshotIdRole:
        return row->snapshot.id;
    default:
        return {};
    }
}

void TimelineModel::setCorrections(QHash<QString, QString> corrections)
{
    if (corrections == m_corrections)
        return;
    m_corrections = std::move(corrections);
    if (rowCount() > 0)
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
}

QString TimelineModel::titleOf(const core::Snapshot &snapshot) const
{
    const QString corrected = m_corrections.value(snapshot.id);
    return corrected.isEmpty() ? core::SnapshotTags::shownTitle(snapshot.subject) : corrected;
}

} // namespace gitease::ui
