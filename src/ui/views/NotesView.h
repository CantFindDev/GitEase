#pragma once

#include "core/model/Snapshot.h"
#include "core/notes/Notes.h"

#include <QColor>
#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class EmptyState;
class NotesListModel;

/// The notes on one snapshot, as the Notes view groups them.
struct NoteGroup {
    core::Snapshot snapshot;
    QColor accent;            ///< the colour of the version the snapshot is on
    QList<core::Note> notes;  ///< oldest first
};

/// Every note on this version's snapshots across the whole workspace, grouped under each
/// snapshot's title like messages under a channel heading, with a box to write another note on the
/// chosen group's snapshot (docs/06).
class NotesView final : public QWidget {
    Q_OBJECT
public:
    explicit NotesView(core::IGitBackend &backend, QWidget *parent = nullptr);

    /// Replaces what is shown, newest snapshot first. `emailFor` turns a note's userId into the
    /// email its writer saves snapshots with, so avatars match; it may answer empty.
    void setGroups(const QList<NoteGroup> &groups, std::function<QString(const QString &)> emailFor);
    /// Scrolls to and highlights one note, and makes its snapshot the one a new note goes on.
    void showNote(const QString &snapshotId, int noteIndex);

signals:
    /// "Show the snapshot" was pressed for the chosen group.
    void snapshotRequested(const gitease::core::Snapshot &snapshot);

private:
    /// Points the note box at the snapshot of the chosen row's group.
    void updateTarget();
    void postNote();

    core::IGitBackend &m_backend;
    NotesListModel *m_model;
    QStackedWidget *m_stack;
    QListView *m_list;
    EmptyState *m_empty;
    QLabel *m_count;
    QLabel *m_target;
    QLineEdit *m_text;
    QPushButton *m_post;
    QPushButton *m_showSnapshot;
};

} // namespace gitease::ui
