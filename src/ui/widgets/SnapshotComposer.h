#pragma once

#include "core/notes/Notes.h"

#include <QWidget>

class QActionGroup;
class QAction;
class QLabel;
class QLineEdit;
class QPlainTextEdit;

namespace gitease::ui {

class MentionCompleter;
class PillButton;
class SplitButton;

// What you write about a snapshot, and the Save button, under the changed files (docs/ui/05 §1a):
// one raised card holding a title, a description that grows as you write, a line that says how to
// save or why you can't yet, and a split button whose menu offers "Save and sync" and putting the
// files aside instead.
//
// A title and a description are two separate fields on purpose (docs/03): the title is the one
// line that appears in History and on a card in the graph, and the description is the room to
// explain. They go to Git as its own subject and body, separated by a blank line.
class SnapshotComposer final : public QWidget {
    Q_OBJECT
public:
    explicit SnapshotComposer(QWidget *parent = nullptr);

    void setFileCounts(int chosen, int total);
    void setSaving(bool saving);
    // Whether the main button saves and then syncs; the menu changes it and it is remembered.
    void setSaveAndSync(bool on);
    bool saveAndSync() const;

    // Empties both fields, after a snapshot was saved.
    void clearMessage();
    /// Puts the keyboard in the title, as the C shortcut does.
    void focusTitle();

    // The whole description as Git stores it: the title, then a blank line and the rest when
    // there is one. Empty when no title has been written.
    QString message() const;

    QString title() const;
    QString description() const;

    /// The note for the team saved with the snapshot (docs/06); empty when none was written.
    QString note() const;
    /// Who that note tags (userIds, or kEveryoneMention).
    QStringList noteMentions() const;
    /// Who a note can tag with "@".
    void setPeople(const QList<core::NotePerson> &people);

signals:
    // `andSync`: sync straight after the snapshot is saved.
    void saveRequested(const QString &message, bool andSync);
    void putAsideRequested();
    // The person chose between "Save" and "Save and sync" in the menu.
    void saveAndSyncChanged(bool on);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void updateButton();
    // Lets the description grow with what is written, from two lines to six, then scroll.
    void fitDescription();

    QLineEdit *m_title;
    QPlainTextEdit *m_description;
    QLabel *m_hint;
    PillButton *m_addNote;   ///< opens the note field; hidden while it is open
    QLineEdit *m_note;       ///< a note for the team, saved in the same snapshot
    MentionCompleter *m_mentions;
    SplitButton *m_save;
    QAction *m_saveOnly;
    QAction *m_saveSync;
    QAction *m_putAside;
    int m_chosen = 0;
    int m_total = 0;
    bool m_saving = false;
    int m_descriptionHeight = 0; // the height the description is growing or shrinking to
    bool m_focused = false; // a field inside has focus: the card shows its outline
};

} // namespace gitease::ui
