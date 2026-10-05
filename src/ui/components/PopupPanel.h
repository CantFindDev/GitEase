#pragma once

#include <QFrame>

class QVBoxLayout;

namespace gitease::ui {

class SearchField;

// A small window that drops down from a control, like the version picker's list: a raised,
// rounded surface with a soft shadow, an optional search field on top, the caller's content, and a
// footer for actions (docs/ui/07 §3). It closes on Esc or when focus leaves it, and gives focus
// back to the control that opened it.
class PopupPanel final : public QFrame {
    Q_OBJECT
public:
    explicit PopupPanel(QWidget *parent = nullptr);

    // Adds a search field at the top and returns it; call once.
    SearchField *addSearch(const QString &placeholder);

    // Where the list or other content goes.
    QVBoxLayout *contentLayout() const { return m_content; }
    // Where the footer's actions go, under a divider.
    QVBoxLayout *footerLayout() const { return m_footer; }

    // Opens under `anchor`, as wide as it (or `width` when given), and moves focus inside.
    void popup(QWidget *anchor, int width = -1);
    /// Opens under `globalAnchor`, a place painted inside `owner` (a row's (+), say), `width` wide;
    /// focus goes back to `owner` when it closes.
    void popupAt(QWidget *owner, const QRect &globalAnchor, int width);

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    int shadowMargin() const;

    QVBoxLayout *m_outer;
    QVBoxLayout *m_content;
    QVBoxLayout *m_footer;
    SearchField *m_search = nullptr;
    QWidget *m_anchor = nullptr;
};

} // namespace gitease::ui
