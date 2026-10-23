#pragma once

#include "app/settings/AppSettings.h"

#include <QDialog>
#include <QList>

#include <functional>

class QLabel;
class QScrollArea;
class QVBoxLayout;
class QWidget;

namespace gitease::ui {

class RailNav;
class SearchField;

// Preferences (docs/ui/03): a list of sections on the left with a search box over it, one section at
// a time on the right as a card of rows (name, a line saying what it does, the control), and every
// matching row of every section while searching. Changes apply immediately (the platform convention
// on macOS, harmless elsewhere), except the safety backup limits, which the window applies when the
// dialog closes.
class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(app::AppSettings &settings, QWidget *parent = nullptr);
    /// Whether Reset GitEase… was confirmed: the dialog closed so GitEase can forget everything and start again.
    bool resetProgramChosen() const { return m_resetProgram; }

signals:
    void themeModeChanged(gitease::app::ThemeMode mode);
    /// A theme added from a file was chosen (its id, ui/theme/ThemeFiles).
    void customThemeChanged(const QString &id);
    void animationModeChanged(app::AnimationMode mode);
    // Advanced mode changed what is on screen, so the window rebuilds the parts that differ.
    void advancedModeChanged(bool advanced);
    // The wording set changed; every sentence has to be read again.
    void wordingChanged();

private:
    /// One section: its heading and explanation, and the card its rows sit in.
    struct Section {
        QWidget *widget;
        QWidget *card;
        QVBoxLayout *rows;
        int nav;             ///< the entry on the left it belongs to
        QString inkToken;    ///< its card's outline colour (a zone), or empty
        QString title;       ///< the headings search matches its rows by
    };
    /// One setting as search sees it: its row, its section and the words it matches.
    struct Row {
        int section;
        QWidget *widget;
        QString words;
        bool advancedOnly = false;
    };

    /// Adds a section with `title` and `intro` (may be empty) to the page and to the list on the left.
    int addSection(const QString &title, const QString &intro, const QString &iconName);
    /// Adds a zone under section `section`: its own heading and a card outlined in `inkToken` (the
    /// red danger zone, the yellow advanced options); returns it
    /// as a section rows can be added to.
    int addZone(int section, const QString &title, const QString &inkToken);
    /// Adds a row to section `section`: `label` and `hint` on the left, `control` on the right; findable
    /// by both and by the section's title.
    void addRow(int section, const QString &label, const QString &hint, QWidget *control, bool advancedOnly = false);
    /// Shows the chosen section, or every row matching the search, and only sections with a row left.
    void applyFilter();
    /// Asks first, then puts every setting in this dialog back to how GitEase starts.
    void confirmReset();
    /// Says what a fresh start forgets, asks, and closes the dialog with resetProgramChosen() when it is confirmed.
    void confirmResetProgram();

    app::AppSettings &m_settings;
    SearchField *m_search;
    RailNav *m_nav;
    QScrollArea *m_scroll;
    QWidget *m_page;
    QLabel *m_nothingFound;
    QList<Section> m_sections;
    QList<Row> m_rows;
    std::function<void()> m_reload; ///< sets every control from the settings again, after a reset
    bool m_resetProgram = false;
};

} // namespace gitease::ui
