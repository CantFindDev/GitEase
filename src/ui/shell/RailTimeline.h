#pragma once

#include "core/history/RailLayout.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/Snapshot.h"
#include "ui/views/NotesView.h"

#include <QAbstractListModel>
#include <QColor>
#include <QSet>
#include <QElapsedTimer>
#include <QHash>
#include <QListView>
#include <QTimer>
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
    /// `expandedIncoming` names the "New online" runs that are open (RailRow::runKey).
    void setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside,
                    const QSet<QString> &expandedIncoming, const core::NotesBySnapshot &notes,
                    const QSet<QString> &collapsedNotes);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    const core::RailRow *railRow(int row) const;
    // The timeline entry a rail row stands for, or null for the Changed files card and headers.
    const core::TimelineRow *timelineRow(int row) const;
    /// The online snapshot an IncomingSnapshot row stands for, or null for every other row.
    const core::Snapshot *incomingSnapshot(int row) const;
    /// The note a Note row shows, or null for every other row.
    const core::Note *note(int row) const;
    /// The email behind a note's userId when that person saved a snapshot in this history, so their
    /// avatar matches the one on their snapshots; empty otherwise.
    QString emailForUserId(const QString &userId) const { return m_emailByUserId.value(userId); }
    const core::Timeline &history() const { return m_history; }
    int changedFiles() const { return m_changedFiles; }
    int toDecide() const { return m_toDecide; }

    // The rail row showing `snapshotId` / kept work `ref`, or -1.
    int rowForSnapshot(const QString &snapshotId) const;
    int rowForKept(const QString &ref) const;
    /// The row of an online snapshot, or of the "New online" summary whose runKey is `key`; -1 if none.
    int rowForIncoming(const QString &snapshotId) const;
    int rowForIncomingRun(const QString &key) const;
    /// The colour of the version being worked on, which the incoming rows share.
    QColor currentLaneColor() const;

private:
    // The sentence a screen reader says for a row (docs/ui/09 §3).
    QString accessibleText(int row) const;

    core::Timeline m_history;
    core::NotesBySnapshot m_notes;
    QHash<QString, QString> m_emailByUserId;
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

    /// Where a snapshot card's notes arrow ("▾ 2") sits in its row, for painting and for clicks.
    static QRect noteToggleRect(const QRect &rowRect);

private:
    void paintChangedFiles(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model) const;
    void paintAuthor(QPainter *painter, const QStyleOptionViewItem &option, const core::RailRow &row) const;
    void paintSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
    /// "NEW ONLINE": a small letter-spaced heading.
    void paintSectionLabel(QPainter *painter, const QStyleOptionViewItem &option) const;
    /// "Ada · 2 snapshots · 1 h ago" with a disclosure arrow that opens it.
    void paintIncomingSummary(QPainter *painter, const QStyleOptionViewItem &option, const core::RailRow &row) const;
    /// A note under its snapshot: a full-width message card with a coloured edge, the writer's
    /// avatar, name and time, what it is about, and the whole message wrapped (docs/06).
    void paintNote(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
    /// How tall a note's card is at `width`, with its message wrapped.
    static int noteHeight(const core::Note &note, int width);
    /// An online snapshot not got yet: a hollow download glyph on the lane and a muted title.
    void paintIncomingSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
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
    /// How much of the "just arrived" highlight a snapshot still has, 1 when it has just come
    /// into the rail and 0 a second later (docs/ui/08 §6).
    qreal arrivalAmount(const QString &snapshotId) const;
    /// How far a just-arrived snapshot's row has opened, eased from 0 to 1 over `motion.normal`;
    /// 1 for every other row, and for all rows of a very long rail, which is never re-laid per frame.
    qreal growAmount(const QString &snapshotId) const;
    /// Every snapshot of this history that has notes, newest first, for the Notes view.
    QList<NoteGroup> noteGroups() const;
    /// Everyone who saved a snapshot in this history, once each, newest first: who a note can tag.
    QList<core::NotePerson> people() const;
    /// The email behind a note's userId, when its writer saved a snapshot in this history.
    QString emailForUserId(const QString &userId) const { return m_model->emailForUserId(userId); }

signals:
    void changedFilesChosen();
    void snapshotChosen(const gitease::core::Snapshot &snapshot);
    void keptChosen(const gitease::core::PutAsideEntry &entry);
    /// An online snapshot that Sync would bring in was picked.
    void incomingChosen(const gitease::core::Snapshot &snapshot);
    /// A "New online" group was picked: its snapshots, newest first, for the Incoming screen.
    void incomingRunChosen(const QList<gitease::core::Snapshot> &snapshots);
    /// A note was picked: the Notes view shows it among all the others.
    void noteChosen(const QString &snapshotId, int noteIndex);
    /// Notes were read again (after a note was added, or the history moved).
    void notesChanged();
    // How many snapshots the search left, for the search box's count.
    void matchCountChanged(int count);
    // A row was right-clicked and chosen: the page shows the same actions its buttons offer.
    void rowMenuRequested(const QPoint &globalPosition);

protected:
    /// Enter, Space and the arrow keys open or close a "New online" summary; the arrow keys also
    /// fold and unfold a snapshot's notes.
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    /// A click on a snapshot's notes arrow folds or unfolds its notes instead of only choosing it.
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void reload();
    /// Marks snapshots the rail has not shown before as just arrived, after the first load.
    void noteArrivals();
    void refreshCounts();
    /// Says which row the person picked. `activated` is a click or a key press, which is what
    /// opens or closes a "New online" summary; moving onto one does not.
    void announce(const QModelIndex &index, bool activated);
    /// The snapshots of the "New online" group that starts at `runKey`, newest first.
    QList<core::Snapshot> incomingRun(const QString &runKey) const;
    /// Opens a closed "New online" summary, or closes an open one, keeping it chosen.
    void toggleIncoming(const QString &runKey);
    /// Hides a snapshot's notes, or shows them again.
    void toggleNotes(const QString &snapshotId);
    /// The snapshot a rail row is, when it is one with notes; null otherwise.
    const core::TimelineRow *snapshotWithNotes(const QModelIndex &index) const;
    // Selects `row` quietly.
    void selectQuietly(int row);

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    RailModel *m_model;
    core::Timeline m_history;
    bool m_showPutAside = true;
    QString m_filter;
    QSet<QString> m_expandedIncoming; ///< "New online" runs opened by the person, by runKey
    core::NotesBySnapshot m_notes;    ///< notes grouped under the history they were loaded with
    QSet<QString> m_collapsedNotes;   ///< snapshots whose notes are folded away
    bool m_loading = false;
    bool m_reloadAgain = false;
    bool m_quiet = false;
    QString m_loadedFor;
    QSet<QString> m_seen;              ///< snapshot ids the rail has shown
    bool m_seenOnce = false;           ///< the first load marks nothing as new
    QHash<QString, qint64> m_arrivedAt; ///< just-arrived snapshots and when, in ms since the epoch
    QTimer *m_arrivalTimer;
    QElapsedTimer m_loadingFor;         ///< how long the current load has taken, for placeholders
};

} // namespace gitease::ui
