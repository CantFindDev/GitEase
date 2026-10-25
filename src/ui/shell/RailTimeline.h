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

class Skeleton;

// The rows of the Timeline rail, as the delegate draws them (docs/ui/04 §6).
class RailModel final : public QAbstractListModel {
    Q_OBJECT
public:
    using QAbstractListModel::QAbstractListModel;

    // Everything the rail shows at once, so the rows and what they point at always agree.
    /// `notesOpenFor` is the one snapshot whose notes are listed under it.
    void setContent(const core::Timeline &history, int changedFiles, int toDecide, bool showPutAside,
                    const core::NotesBySnapshot &notes, const QString &notesOpenFor);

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
    /// True until the project's first status is read, so the card does not claim "No changes" early.
    bool waiting() const { return m_waiting; }
    void setWaiting(bool waiting) { m_waiting = waiting; }
    /// The corrected titles to show instead of the snapshots' own (docs/03, Case C).
    void setCorrections(QHash<QString, QString> corrections) { m_corrections = std::move(corrections); }
    /// The corrected title of `snapshotId`, or empty.
    QString correction(const QString &snapshotId) const { return m_corrections.value(snapshotId); }
    /// Every snapshot's tag ids, and the project's tags to draw them with.
    void setTags(QHash<QString, QStringList> sets, QList<core::TagDefinition> definitions)
    {
        m_tagSets = std::move(sets);
        m_tagDefinitions = std::move(definitions);
    }
    /// The tags on `snapshotId` the project still has, in the order chosen.
    QList<core::TagDefinition> tagsOn(const QString &snapshotId) const;
    /// Files the person using GitEase has reserved, anywhere in the project; the card lists them after the count.
    int reservedByYou() const { return m_reservedByYou; }
    void setReservedByYou(int count) { m_reservedByYou = count; }

    // The rail row showing `snapshotId` / kept work `ref`, or -1.
    int rowForSnapshot(const QString &snapshotId) const;
    int rowForKept(const QString &ref) const;
    /// The row of an online snapshot not got yet; -1 if none.
    int rowForIncoming(const QString &snapshotId) const;
    /// The colour of the version being worked on, which the incoming rows share.
    QColor currentLaneColor() const;

private:
    QHash<QString, QString> m_corrections;
    QHash<QString, QStringList> m_tagSets;
    QList<core::TagDefinition> m_tagDefinitions;
    // The sentence a screen reader says for a row (docs/ui/09 §3).
    QString accessibleText(int row) const;

    core::Timeline m_history;
    core::NotesBySnapshot m_notes;
    QHash<QString, QString> m_emailByUserId;
    QList<core::RailRow> m_rows;
    int m_changedFiles = 0;
    int m_toDecide = 0;
    bool m_waiting = true;
    int m_reservedByYou = 0;
};

// Paints the rail's rows: the Changed files card, author headers, snapshot cards on the version's
// lane, and kept work in the kept-work colour (docs/ui/04 §7). No widget per row.
class RailDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    /// Where a snapshot card's notes arrow ("▾ 2") sits in its row, for painting and for clicks;
    /// left of the "not uploaded yet" mark when the snapshot has one.
    static QRect noteToggleRect(const QRect &rowRect, const QDateTime &when, bool notUploaded);
    /// Where the "not uploaded yet" mark sits: the rightmost mark on a card, left of its date (`when`).
    static QRect uploadMarkRect(const QRect &rowRect, const QDateTime &when);
    /// The second line of a snapshot card that has tags: the tags, then the (+) that adds one.
    /// `expanded`: the card is the chosen one, so its author line sits between title and tags.
    static QRect tagLineRect(const QRect &rowRect, bool expanded);
    /// Where the (+) sits in a card showing `tags`: after the last tag that fits, or at the right
    /// end of the title line when there are none.
    static QRect addButtonRect(const QRect &rowRect, const QList<core::TagDefinition> &tags, bool expanded);
    /// The tags and the (+) together: clicking anywhere on them opens the picker.
    static QRect tagsAreaRect(const QRect &rowRect, const QList<core::TagDefinition> &tags, bool expanded);
    /// The height of the card for `entry`: one line for kept work and untagged snapshots, two with tags.
    /// Chosen (`expanded`), a snapshot card also shows who saved it and when, and its tag line.
    static int cardRowHeight(const RailModel &model, const core::TimelineRow &entry, bool expanded);

private:
    void paintChangedFiles(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model) const;
    void paintSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
    /// A note under its snapshot: a full-width message card with a coloured edge, the writer's
    /// avatar, name and time, what it is about, and the whole message wrapped (docs/06).
    void paintNote(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
    /// How tall a note's card is at `width`, with its message wrapped.
    static int noteHeight(const core::Note &note, int width);
    /// An online snapshot not got yet: a download glyph on a dashed lane, and a faded card with a
    /// dashed outline, the look All versions gives the same snapshots.
    void paintIncomingSnapshot(QPainter *painter, const QStyleOptionViewItem &option, const RailModel &model, int row) const;
};

// The Timeline rail's list: what changed now, then the current version's history, grouped by who
// saved it (docs/ui/04). It loads by itself when the project changes and says what was picked.
class RailTimeline final : public QListView {
    Q_OBJECT
public:
    explicit RailTimeline(core::IGitBackend &backend, QWidget *parent = nullptr);

    // Shows kept work in the list where it was put aside, while the Put aside section is open.
    void setShowPutAside(bool show);
    /// Covers the list with a skeleton until `version`'s snapshots have loaded (a switch started).
    void beginSwitch(const QString &version);
    /// Takes the skeleton away again, for a switch that did not happen.
    void endSwitch();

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
    /// The newest saved snapshot of this version (not a note, not put-aside work), or an empty one.
    core::Snapshot latestSnapshot() const;
    /// Where snapshot `snapshotId` stands in this version's history, 0 the newest; -1 when it isn't in it.
    int snapshotPlace(const QString &snapshotId) const;
    /// The id of the snapshot at `place` counted as snapshotPlace() does, or empty.
    QString snapshotAtPlace(int place) const;
    /// The email behind a note's userId, when its writer saved a snapshot in this history.
    QString emailForUserId(const QString &userId) const { return m_model->emailForUserId(userId); }

signals:
    /// A note that tags this person appeared during this session (never on the first look).
    void mentionedYou(const gitease::core::Note &note);
    /// New online snapshots appeared during this session (never on the first look), by these
    /// authors' emails: what producer tags play for (docs/08).
    void teammateWorkArrived(const QStringList &emails);
    void changedFilesChosen();
    void snapshotChosen(const gitease::core::Snapshot &snapshot);
    void keptChosen(const gitease::core::PutAsideEntry &entry);
    /// An online snapshot that Sync would bring in was picked.
    void incomingChosen(const gitease::core::Snapshot &snapshot);
    /// A note was picked: the Notes view shows it among all the others.
    void noteChosen(const QString &snapshotId, int noteIndex);
    /// A snapshot's note mark was clicked (or Right pressed on it): Notes shows that snapshot's notes alone.
    void notesRequested(const QString &snapshotId);
    /// Notes were read again (after a note was added, or the history moved).
    void notesChanged();
    // How many snapshots the search left, for the search box's count.
    void matchCountChanged(int count);
    // A row was right-clicked and chosen: the page shows the same actions its buttons offer.
    void rowMenuRequested(const QPoint &globalPosition);
    /// The Changed files card was right-clicked and chosen.
    void changedFilesMenuRequested(const QPoint &globalPosition);
    /// A snapshot not got yet was right-clicked and chosen.
    void incomingMenuRequested(const QPoint &globalPosition);

protected:
    /// The arrow keys open and fold the chosen snapshot's notes.
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    /// A click on a snapshot's notes arrow folds or unfolds its notes instead of only choosing it.
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    /// Emits mentionedYou for notes tagging this person that weren't there at the last look.
    void noteMentions();
    QSet<QString> m_mentionsSeen; ///< note entries already seen, as "<path>#<entry id>"
    bool m_mentionsSeenOnce = false;
    QSet<QString> m_incomingSeen; ///< the online snapshots already seen, so only new ones play a tag
    bool m_incomingSeenOnce = false;
    void reload();
    Skeleton *m_switchCover = nullptr;
    QString m_switchTarget; ///< the version a switch is going to; its first load ends the skeleton
    /// Marks snapshots the rail has not shown before as just arrived, after the first load.
    void noteArrivals();
    void refreshCounts();
    /// Says which row the person picked.
    void announce(const QModelIndex &index);
    /// The snapshot a rail row is, when it is one with notes; null otherwise.
    const core::TimelineRow *snapshotWithNotes(const QModelIndex &index) const;
    // Selects `row` quietly.
    void selectQuietly(int row);

    core::IGitBackend &m_backend;
    core::RepositoryState &m_state;
    RailModel *m_model;
    core::Timeline m_history;
    bool m_showPutAside = false;
    QString m_filter;
    core::NotesBySnapshot m_notes;    ///< notes grouped under the history they were loaded with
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
