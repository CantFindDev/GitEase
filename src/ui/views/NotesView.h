#pragma once

#include "core/model/Snapshot.h"
#include "core/notes/Notes.h"

#include <QColor>
#include <QWidget>

#include <functional>
#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QStackedWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class Switch;

class EmptyState;
class FileRefCompleter;
class MentionCompleter;
class NotesListModel;
class SearchField;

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
    /// Shows only the notes on one snapshot, under a bar naming it with "Show all notes" (docs/06).
    void showSnapshotNotes(const QString &snapshotId);
    /// Shows every note again.
    void showAllNotes();
    /// Who a note can tag with "@", offered while writing one.
    void setPeople(const QList<core::NotePerson> &people);
    /// Where the "#" file list comes from: the files to offer first, then every project file.
    void setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles);

protected:
    /// A click on a "#file" reference in a listed note follows it (NoteLinks).
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    /// "Show the snapshot" was pressed for the chosen group.
    void snapshotRequested(const gitease::core::Snapshot &snapshot);

private:
    /// Points the note box at the snapshot of the chosen row's group, and offers Edit and Delete
    /// on a note of the user's own.
    void updateTarget();
    void postNote();
    /// Shows the groups that pass the search, the age and "Mentions me", in the list.
    void applyFilter();
    /// Asks who is using GitEase, for whose notes may be edited and which tag them.
    void readWhoIAm();
    /// Puts the chosen note's words in the box to be changed; Post then saves the change.
    void startEditing();
    /// Leaves editing, emptying the box.
    void stopEditing();
    /// Asks, then deletes the chosen note of the user's own.
    void deleteChosen();
    /// The note on the chosen row, when it is the user's own; null otherwise.
    const core::Note *myChosenNote() const;

    core::IGitBackend &m_backend;
    NotesListModel *m_model;
    QStackedWidget *m_stack;
    QListView *m_list;
    EmptyState *m_empty;
    QLabel *m_count;
    QLabel *m_target;
    QWidget *m_writeRow = nullptr; ///< the line saying what a note would be about and the box to write it; hidden with no notes shown
    QLineEdit *m_text;
    QPushButton *m_post;
    QPushButton *m_showSnapshot;
    QPushButton *m_edit;
    QPushButton *m_delete;
    QPushButton *m_cancelEdit;
    MentionCompleter *m_mentions;
    FileRefCompleter *m_fileRefs;
    SearchField *m_search;
    QComboBox *m_age;
    Switch *m_mentionsMe;
    QWidget *m_scopeBar;            ///< "Notes on “title”" and Show all notes, while one snapshot is shown
    QLabel *m_scopeTitle;
    QPushButton *m_onlyThis;        ///< shows only the chosen group's snapshot
    QString m_scope;                ///< the snapshot whose notes are shown alone; empty for all
    QList<NoteGroup> m_allGroups;   ///< every group, before the filter
    std::function<QString(const QString &)> m_emailFor;
    QString m_me;                   ///< the user's note userId, empty until read
    std::optional<core::Note> m_editing; ///< the note whose words the box holds, while editing
};

} // namespace gitease::ui
