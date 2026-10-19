#pragma once

#include "ui/theme/ThemeDraft.h"

#include <QDialog>

class QLabel;
class QListView;
class QListWidget;
class QListWidgetItem;
class QStandardItemModel;
class QTimer;

namespace gitease::ui {

class CodeEditor;
class ColorPicker;
class PillButton;
class SearchField;

/// The theme editor (Settings → Look → Edit themes…): the themes on the left (Dark and Light,
/// then the ones people made), the chosen theme's colours in groups in the middle, and a picker
/// for the chosen colour on the right. Choosing a theme fills the colours with its own and shows
/// it in the whole program at once, and so does every change to a colour. A built-in theme can't
/// be written over: changing one and saving makes a new theme. The theme chosen when the editor
/// closes is the one in use.
class ThemeEditorDialog final : public QDialog {
    Q_OBJECT
public:
    /// Opens on the theme in use: the added theme `customTheme` (its id), or with none the
    /// built-in one that is on screen.
    explicit ThemeEditorDialog(const QString &customTheme, QWidget *parent = nullptr);

    /// The id of the added theme chosen, or empty when a built-in one is.
    QString chosenCustom() const { return m_id; }
    /// Whether the chosen theme is a dark one.
    bool chosenDark() const { return m_draft.isDark(); }
    /// Whether another theme is chosen than the one the editor opened on.
    bool choiceChanged() const { return m_id != m_openedId || m_draft.isDark() != m_openedDark; }

    /// Closing with changes not saved asks about them first.
    void done(int result) override;

private:
    /// Lists the themes again and chooses `id`, or the built-in `dark` one when `id` is empty.
    void listThemes(const QString &id, bool dark);
    /// Another theme was clicked: asks about unsaved changes, then shows its colours.
    void themeChosen(QListWidgetItem *current, QListWidgetItem *previous);
    /// Reads the theme of `item` into the draft and fills the colours.
    void openTheme(QListWidgetItem *item);
    /// Fills the list of colours for what is searched, keeping the chosen one chosen.
    void fillSlots();
    /// Shows the colour `token` in the picker.
    void chooseSlot(const QString &token);
    /// The picker chose `color` for the chosen slot.
    void colourEdited(const QColor &color);
    /// Draws the whole program with the draft, and brings the buttons and swatches in step.
    void showDraft();
    void refreshButtons();

    /// Keeps the draft: over its own file, or as a new theme when it is a built-in one.
    bool save();
    /// Asks for a name and keeps the draft as a new theme, which is then the chosen one.
    bool saveAsNew();
    void rename();
    void remove();
    /// Asks what to do with changes not saved; false means stay where we are.
    bool leaveChanges();
    /// Asks for a theme's name, starting from `start`; empty when the person gave up or another
    /// theme than `ownId` has the name.
    QString askName(const QString &title, const QString &start, const QString &ownId);
    /// Whether to keep a theme whose words would be hard to read.
    bool acceptsHardToRead();
    /// Right-click on a theme: the same as the buttons under the list.
    void showThemeMenu(const QPoint &position);
    /// The name a slot is listed under.
    static QString slotLabel(const QString &token);

    QListWidget *m_themes;
    SearchField *m_search;
    QListView *m_slots;
    QStandardItemModel *m_slotModel;
    QLabel *m_slotName;
    QLabel *m_slotGroup;
    ColorPicker *m_picker;
    CodeEditor *m_codeSample; ///< shown while a code colour is chosen
    PillButton *m_putBack;
    PillButton *m_rename;
    PillButton *m_remove;
    PillButton *m_undo;
    PillButton *m_saveAs;
    PillButton *m_save;
    QTimer *m_previewSoon; ///< a drag changes a colour many times a second; the program is redrawn a little after

    ThemeDraft m_draft;
    QString m_id;    ///< the added theme being edited, or empty for a built-in one
    QString m_name;  ///< what the theme is called
    QString m_token; ///< the colour in the picker
    QString m_openedId;
    bool m_openedDark = true;
};

} // namespace gitease::ui
