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

    // Shows only the snapshots whose title, description or author contains `text`, ignoring case.
    // An empty text shows them all. Row numbers outside this class are always view rows, so
    // everything that takes one translates it back to the timeline itself.
    void setFilter(const QString &text);
    /// The corrected titles to show instead of the snapshots' own (docs/03, Case C).
    void setCorrections(QHash<QString, QString> corrections);
    /// The title a row shows: its correction, or its own title without the tag.
    QString titleOf(const core::Snapshot &snapshot) const;
    QString filter() const { return m_filter; }
    // How many snapshots the timeline holds, whatever the filter is showing.
    int totalCount() const { return int(m_timeline.rows.size()); }

    const core::TimelineRow *rowAt(int row) const;
    QList<int> arrowsAt(int row) const;
    QList<int> tipLanesAt(int row) const;
    bool startsNewDay(int row) const;
    int rowForSnapshot(const QString &id) const;
    // The row holding the kept work saved under `ref`, or -1.
    int rowForKept(const QString &ref) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;

private:
    QHash<QString, QString> m_corrections;
    // Which rows of the timeline are on screen, in order. Rebuilt whenever the filter changes.
    void rebuildVisible();
    // The timeline row a view row stands for, or -1.
    int sourceRow(int viewRow) const;

    QString m_filter;
    QList<int> m_visible;
    core::Timeline m_timeline;
    QHash<int, QList<int>> m_arrowsByRow; // row -> indexes into timeline().arrows
    QHash<int, QList<int>> m_tipsByRow;   // row -> lanes whose version currently ends here
};

} // namespace gitease::ui
