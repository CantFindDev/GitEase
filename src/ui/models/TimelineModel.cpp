#include "ui/models/TimelineModel.h"

#include "ui/KeptWorkText.h"

namespace gitease::ui {

TimelineModel::TimelineModel(QObject *parent)
    : QAbstractListModel(parent)
{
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
    endResetModel();
}

const core::TimelineRow *TimelineModel::rowAt(int row) const
{
    return row >= 0 && row < m_timeline.rows.size() ? &m_timeline.rows[row] : nullptr;
}

bool TimelineModel::startsNewDay(int row) const
{
    if (row <= 0)
        return true;
    return m_timeline.rows[row].snapshot.when.date() != m_timeline.rows[row - 1].snapshot.when.date();
}

int TimelineModel::rowForSnapshot(const QString &id) const
{
    for (int i = 0; i < m_timeline.rows.size(); ++i) {
        if (m_timeline.rows[i].snapshot.id == id)
            return i;
    }
    return -1;
}

int TimelineModel::rowForKept(const QString &ref) const
{
    for (int i = 0; i < m_timeline.rows.size(); ++i) {
        if (m_timeline.rows[i].isKept && m_timeline.rows[i].kept.ref == ref)
            return i;
    }
    return -1;
}

int TimelineModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_timeline.rows.size());
}

QVariant TimelineModel::data(const QModelIndex &index, int role) const
{
    const core::TimelineRow *row = rowAt(index.row());
    if (!row || index.parent().isValid())
        return {};
    switch (role) {
    case Qt::DisplayRole:
        return row->isKept ? KeptWorkText::title(row->kept) : row->snapshot.subject;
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

} // namespace gitease::ui
