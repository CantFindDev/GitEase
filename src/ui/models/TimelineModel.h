#pragma once

#include "core/model/Timeline.h"

#include <QAbstractListModel>
#include <QHash>

namespace gitease::ui {

// One row per snapshot, newest first. The delegate reads lanes and arrows through timeline().
class TimelineModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        SnapshotIdRole = Qt::UserRole + 1,
    };

    explicit TimelineModel(QObject *parent = nullptr);

    void setTimeline(core::Timeline timeline);
    const core::Timeline &timeline() const { return m_timeline; }

    const core::TimelineRow *rowAt(int row) const;
    QList<int> arrowsAt(int row) const { return m_arrowsByRow.value(row); }
    QList<int> tipLanesAt(int row) const { return m_tipsByRow.value(row); }
    bool startsNewDay(int row) const;
    int rowForSnapshot(const QString &id) const;
    // The row holding the kept work saved under `ref`, or -1.
    int rowForKept(const QString &ref) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;

private:
    core::Timeline m_timeline;
    QHash<int, QList<int>> m_arrowsByRow; // row -> indexes into timeline().arrows
    QHash<int, QList<int>> m_tipsByRow;   // row -> lanes whose version currently ends here
};

} // namespace gitease::ui
