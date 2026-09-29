#pragma once

#include "core/history/RailLayout.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/Snapshot.h"

#include <QAbstractListModel>
#include <QListView>
#include <QStyledItemDelegate>

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}

namespace gitease::ui {

// The rows of the Timeline rail, as the delegate draws them (docs/ui/04 §6).
class RailModel final : public QAbstractListModel {
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;

    // Everything the rail shows at once, so the rows and what they point at always agree.
    void setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    const core::RailRow *railRow(int row) const;
    // The timeline entry a rail row stands for, or null for the Changed files card and headers.
    const core::TimelineRow *timelineRow(int row) const;
    const core::Timeline &history() const { return m_history; }
    int changedFiles() const { return m_changedFiles; }
    int toDecide() const { return m_toDecide; }

    // The rail row showing `snapshotId` / kept work `ref`, or -1.
    int rowForSnapshot(const QString &snapshotId) const;
    int rowForKept(const QString &ref) const;

private:
    // The sentence a screen reader says for a row (docs/ui/09 §3).
    QString accessibleText(int row) const;

    core::Timeline m_history;
    QList<core::RailRow> m_rows;
    int m_changedFiles = 0;
    int m_toDecide = 0;
};

// Paints the rail's rows: the Changed files card, author headers, snapshot cards on the version's
// lane, and kept work in the kept-work colour (docs/ui/04 §7). No widget per row.
class RailDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    void paintChangedFiles(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model) const;
    void paintAuthor(QPainter *painter, const QStyleOptionViewItem &option, const core::RailRow &row) const;
    void paintSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
};

// The Timeline rail's list: what changed now, then the current version's history, grouped by who
// saved it (docs/ui/04). It loads by itself when the project changes and says what was picked.
class RailTimeline final : public QListView {
    Q_OBJECT
public:
    explicit RailTimeline(core::IGitBackend &backend, QWidget *parent = nullptr);

    // Shows or hides kept work in the list (the rail footer's switch).
    void setShowPutAside(bool show);

    // Selects the Changed files card without announcing it, for when the page chose it.
    void selectChangedFiles();
    // Selects the row of a snapshot or of kept work, without announcing it.
    void selectSnapshot(const QString &snapshotId);
    void selectKept(const QString &ref);
    // Clears the selection, for when a section that is not in the list is on screen.
    void clearChoice();
    // Keeps only snapshots whose title, description or author contain `text`; empty shows all.
    void setFilter(const QString &text);

signals:
    void changedFilesChosen();
    void snapshotChosen(const gitease::core::Snapshot &snapshot);
    void keptChosen(const gitease::core::PutAsideEntry &entry);
    // How many snapshots the search left, for the search box's count.
    void matchCountChanged(int count);
    // A row was right-clicked and chosen: the page shows the same actions its buttons offer.
    void rowMenuRequested(const QPoint &globalPosition);

private:
    void reload();
    void refreshCounts();
    // Says which row the person picked.
    void announce(const QModelIndex &index);
    // Selects `row` quietly.
    void selectQuietly(int row);

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    RailModel *m_model;
    core::Timeline m_history;
    bool m_showPutAside = true;
    QString m_filter;
    bool m_loading = false;
    bool m_reloadAgain = false;
    bool m_quiet = false;
    QString m_loadedFor;
};

} // namespace gitease::ui
