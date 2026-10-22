#pragma once

#include "core/local/Drafts.h"
#include "core/notes/Notes.h"

#include <QWidget>

#include <functional>

class QActionGroup;
class QBoxLayout;
class QHBoxLayout;
class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QVariantAnimation;
class QPlainTextEdit;

namespace gitease::ui {

class Switch;

class FileRefCompleter;
class FlowLayout;
class MentionCompleter;
class PillButton;
class SplitButton;

// What you write about a snapshot, and the Save button, above the changed files and laid out like a
// saved snapshot's header (docs/ui/05 §1a, owner feedback 2026-10-01 FL-1): one raised card holding
// a title, a description that grows as you write, a row of actions (Save, whose menu offers "Save
// and sync", Put aside, and whatever the screen adds) with a line that says how to save or why you
// can't yet, and "Leave a note on this snapshot".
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
    /// The description height the person dragged the composer's bottom edge to; 0 sizes it to its text.
    void setChosenDescriptionHeight(int height);

    // Empties both fields, after a snapshot was saved.
    void clearMessage();
    /// Puts the keyboard in the title, as the C shortcut does.
    void focusTitle();

    // The whole description as Git stores it: the title, then a blank line and the rest when
    // there is one. Empty when no title has been written.
    QString message() const;

    QString title() const;
    QString description() const;

    /// The title and description as written, untrimmed, for keeping between sessions.
    core::Draft draft() const;
    /// Puts a kept draft into the fields without reporting it as a change.
    void setDraft(const core::Draft &draft);

    /// The note for the team saved with the snapshot (docs/06); empty when none was written.
    QString note() const;
    /// Who that note tags (userIds, or kEveryoneMention).
    QStringList noteMentions() const;
    /// Who a note can tag with "@".
    void setPeople(const QList<core::NotePerson> &people);
    /// Where the "#" file list comes from: the files to offer first, then every project file.
    void setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles);
    /// Adds a screen's own action to the row after Put aside and before Save, in the order added.
    void addAction(QWidget *action);

    /// Advanced mode adds the tag's part of the project and the "breaks something" mark (docs/01).
    void setAdvanced(bool advanced);
    /// Reads the conventions again, after the project's lists changed.
    void refreshTags();
    /// Where the Tags button gets the project's tags, and what it calls when the picker edited them.
    void setTagSource(std::function<QList<core::TagDefinition>()> definitions,
                      std::function<void(const QList<core::TagDefinition> &)> edited);
    /// The tags chosen for the next save, as ids.
    QStringList chosenTags() const { return m_chosenTags; }
    /// Forgets the chosen tags, after a save.
    void clearChosenTags();

signals:
    // `andSync`: sync straight after the snapshot is saved.
    void saveRequested(const QString &message, bool andSync);
    void putAsideRequested();
    /// The title or description was edited by the person, or emptied after a save.
    void draftChanged();
    // The person chose between "Save" and "Save and sync" in the menu.
    void saveAndSyncChanged(bool on);
    /// The person dragged the bottom edge (a height in pixels) or double-clicked it (0, automatic).
    void chosenDescriptionHeightChanged(int height);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void updateButton();
    /// Gives the action buttons as many lines as they need beside Save, so each keeps its words.
    void fitActions();
    /// Shows the note field under the actions, greys its button and puts the caret in it.
    void openNote();
    /// Hides the note field; text in it goes with the save, and reopening shows it again.
    void closeNote();
    /// Empties the note field and hides it: the snapshot is saved without a note.
    void discardNote();
    /// Lays out the card and every layout around it at once, so a gliding height moves them together.
    void settleLayouts();
    /// Glides the note field open or shut to match `m_noteOpen`; at once with animations off.
    void glideNote();
    /// Hides the note field when it is empty and a click or the focus went to `target` outside it.
    void foldEmptyNote(QWidget *target);
    // Lets the description grow with what is written, from two lines to six, then scroll.
    void fitDescription();
    /// Whether a point is on the grip at the composer's bottom edge, where dragging resizes the description.
    bool onResizeEdge(const QPoint &point) const;
    /// A dragged description height kept between 2 lines and three quarters of the window.
    int clampChosenHeight(int height) const;
    /// Fills the tag picker with a coloured dot per tag; again when the theme changes.
    void fillTags();
    /// Shows the scope and breaking fields only in Advanced mode with a tag chosen.
    void updateTagExtras();
    /// Advanced mode: shows the first line Git will get, tag and scope included.
    void updatePreview();
    /// Shows the chosen tags' names on the Tags button, or "Tags" when there are none.
    void showChosenTags();

    class ChipComboBox *m_tag; ///< the convention, "No convention" first (docs/01, Commit flags)
    PillButton *m_tags;    ///< opens the tag picker for the next save; first in the action row
    QStringList m_chosenTags;
    std::function<QList<core::TagDefinition>()> m_tagDefinitions;
    std::function<void(const QList<core::TagDefinition> &)> m_tagsEdited;
    QLineEdit *m_scope;    ///< the part of the project the tag is about; Advanced mode only
    Switch *m_breaking; ///< "breaks something others use"; Advanced mode only
    bool m_advanced = false;
    QLabel *m_preview = nullptr; ///< Advanced mode: "feat(menu)!: title" as Git will get it
    QLineEdit *m_title;
    QPlainTextEdit *m_description;
    QLabel *m_hint;
    PillButton *m_addNote;   ///< opens the note field; greyed while it is open, when a click throws the note away
    QWidget *m_noteBox;      ///< the note field and its Add note button; shown while a note is being written
    QLineEdit *m_note;       ///< a note for the team, saved in the same snapshot
    PillButton *m_confirmNote; ///< closes the box, keeping the note for the save
    QVariantAnimation *m_noteGlide = nullptr; ///< the box's height while it opens or shuts
    bool m_noteOpen = false;   ///< the note box is open, or gliding open
    MentionCompleter *m_mentions;
    FileRefCompleter *m_fileRefs;
    SplitButton *m_save;
    QAction *m_saveOnly;
    QAction *m_saveSync;
    PillButton *m_putAside;
    QWidget *m_actionBar; ///< Tags, Add note, Put aside and the screen's own actions, wrapping left of Save
    FlowLayout *m_actions;
    QBoxLayout *m_actionRow; ///< the action bar beside Save, or over it when the bar would need more than two lines
    int m_chosen = 0;
    int m_total = 0;
    bool m_saving = false;
    bool m_restoringDraft = false; ///< setDraft is filling the fields: no draftChanged
    bool m_noteAdded = false;     ///< the closed note box holds a note for the save: the button reads "Edit note"
    int m_descriptionHeight = 0; // the height the description is growing or shrinking to
    int m_chosenHeight = 0;      // dragged by the person; 0 follows the text
    bool m_overEdge = false;     // the pointer is on the bottom edge that resizes the description
    int m_dragFromY = -1;        // where a drag of the bottom edge started, -1 when not dragging
    int m_dragFromHeight = 0;    // the description's height when that drag started
    bool m_focused = false; // a field inside has focus: the card shows its outline
};

} // namespace gitease::ui
