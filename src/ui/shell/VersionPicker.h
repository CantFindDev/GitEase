#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QList>

class QListWidget;
class QMenu;

namespace gitease::ui {

class PillButton;
class PopupPanel;
class SearchField;

// "You're working on: ● main ▾" as one control, and the popup it opens (docs/ui/04 §3): a search
// box, every version with its colour and plain tags, and underneath the things you do with versions
// -- start a new one, bring changes in, rename or remove. Nothing here runs git; it says what was
// picked and the page does it.
class VersionPicker final : public QAbstractButton {
    Q_OBJECT
public:
    struct Entry {
        QString name;
        QColor color;
        bool current = false;   // the version the project folder is on
        bool isDefault = false; // main / master
        bool online = true;     // false: this version was never uploaded
    };

    explicit VersionPicker(QWidget *parent = nullptr);

    // The versions to list, current one included; `visiting` shows "an old snapshot" as the value.
    void setVersions(const QList<Entry> &entries, bool visiting, const QString &visitingText);
    // What the closed control says when there is nothing to pick yet ("Nothing saved yet").
    void setPlaceholder(const QString &text);
    // The menus the footer's "Bring in changes from…" and "Rename, remove…" open; owned by the page.
    void setMenus(QMenu *bringIn, QMenu *more);
    // Whether starting a version and bringing changes in are possible right now.
    void setFooterEnabled(bool newVersion, bool bringIn, bool more);
    /// Whether lining versions up is possible right now (another version to line up with).
    void setLineUpEnabled(bool enabled);
    /// Opens the list of versions under the picker, as a click or the V shortcut does.
    void openPopup();
    /// Closes the list of versions, e.g. before an action chosen from a row's menu opens a window.
    void closePopup();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void versionPicked(const QString &name);
    void newVersionRequested();
    /// "Line up versions…" was chosen; the page opens the window that picks them.
    void lineUpRequested();
    /// A row was right-clicked; the page shows that version's menu at `globalPosition`.
    void versionMenuRequested(const QString &name, const QPoint &globalPosition);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Fills the popup's list with the versions matching the search.
    void fillList(const QString &filter);

    QList<Entry> m_entries;
    bool m_visiting = false;
    QString m_visitingText;
    QString m_placeholder;
    PopupPanel *m_popup;
    SearchField *m_search;
    QListWidget *m_list;
    PillButton *m_newVersion;
    PillButton *m_bringIn;
    PillButton *m_lineUp;
    PillButton *m_more;
    QMenu *m_bringInMenu = nullptr;
    QMenu *m_moreMenu = nullptr;
};

} // namespace gitease::ui
