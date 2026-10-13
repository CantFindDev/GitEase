#pragma once

#include "core/history/Activity.h"
#include "core/model/Snapshot.h"

#include <QWidget>

class QBoxLayout;
class QLabel;
class QListView;
class QStackedWidget;
class QStandardItemModel;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}

namespace gitease::ui {

class ActivityBars;
class ActivityDonut;
class ActivityLegend;
class ActivitySnapshotModel;
class EmptyState;
class PaneHeader;
class PillButton;
class SegmentedToggle;
class Skeleton;
struct ActivitySeries;

/// The Activity section: who saved how much and how steadily, over every version. A chart of
/// snapshots over time and a ring of each person's share, then the people in order (overall, by
/// snapshots or by steadiness) beside the snapshots themselves; choosing a person picks them out
/// in the charts and lists only theirs.
class ActivityView final : public QWidget {
    Q_OBJECT
public:
    explicit ActivityView(core::IGitBackend &backend, QWidget *parent = nullptr);

    /// Loads only while on screen, and again when the project changed while it was not.
    void setActive(bool active);

signals:
    /// A snapshot in the list was clicked: show it where its files and details are.
    void snapshotRequested(const gitease::core::Snapshot &snapshot);

protected:
    /// Puts the charts, and the two lists, side by side when there is room and under each other when not.
    void resizeEvent(QResizeEvent *event) override;

private:
    /// Reads every snapshot again.
    void reload();
    /// Works the summary out again for the chosen range and order, and shows it.
    void rebuild();
    /// Lists `email`'s snapshots and picks them out in the charts; empty goes back to everyone.
    void choosePerson(const QString &email);
    /// Fills the list of snapshots for whoever is chosen.
    void showSnapshots();
    /// The charts' colours: a series per person the theme has a colour for, the rest as one.
    QList<ActivitySeries> buildSeries() const;
    /// The key the charts know `person` by: their own, or the shared one of everyone past the colours.
    QString seriesKey(const core::PersonActivity &person) const;
    /// Right-click on a person or a snapshot: the same as clicking it, by name.
    void showPersonMenu(const QPoint &position);
    void showSnapshotMenu(const QPoint &position);
    /// What the snapshots were loaded for; a different answer means they are out of date.
    QString stateKey() const;

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    PaneHeader *m_header;
    SegmentedToggle *m_range;
    SegmentedToggle *m_order;
    QStackedWidget *m_stack;
    QWidget *m_content;
    EmptyState *m_empty;
    Skeleton *m_skeleton;
    QBoxLayout *m_chartsRow;
    QBoxLayout *m_listsRow;
    ActivityBars *m_bars;
    ActivityDonut *m_donut;
    ActivityLegend *m_legend;
    QListView *m_people;
    QStandardItemModel *m_peopleModel;
    QListView *m_snapshotList;
    ActivitySnapshotModel *m_snapshotModel;
    QLabel *m_snapshotsHeading;
    PillButton *m_everyone;

    QList<core::Snapshot> m_snapshots; ///< every snapshot of the project, as loaded
    core::ActivitySummary m_summary;
    QString m_chosen; ///< the email of the person picked out, or empty for everyone
    bool m_active = false;
    bool m_loading = false;
    bool m_loaded = false;
    bool m_reloadAgain = false;
    QString m_loadedFor;
};

} // namespace gitease::ui
