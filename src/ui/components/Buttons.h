#pragma once

#include "ui/theme/Motion.h"

#include <QPushButton>
#include <QToolButton>

class QMenu;

namespace gitease::ui {

// A rounded button painted from the theme (docs/ui/07 §2). Primary is the one obvious action of a
// pane (accent fill); secondary is a raised button; ghost has no fill until hovered; danger is a
// secondary button whose words and icon are in the deleted colour, never a red block.
class PillButton : public QPushButton {
    Q_OBJECT
public:
    /// Danger: red words on a quiet button (Discard…). Destructive: a solid red button for the one
    /// action that can't be taken back (Delete this profile), like GitHub's danger zone.
    enum class Variant { Primary, Secondary, Ghost, Danger, Destructive };

    PillButton(const QString &text, Variant variant, QWidget *parent = nullptr);

    // Changes the look without rebuilding the button, e.g. Sync going quiet once up to date.
    void setVariant(Variant variant);
    Variant variant() const { return m_variant; }

    // The registry icon shown beside the words; empty for none.
    void setIconName(const QString &name);
    /// The icon's size in logical pixels; 0 (the default) follows the `icon.sm` token.
    void setIconPixels(int pixels);
    /// A colour token for the words and icon while enabled, in place of the variant's own, also
    /// laid faintly under the button like the window buttons' tint (Put aside, Discard…); empty
    /// restores the variant's.
    void setInkToken(const QString &token);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

    // The part of the button the label is drawn in; SplitButton keeps room for its menu part.
    virtual QRect labelRect() const;

    // The colour token for the label and icon in the current state.
    QString inkToken() const;

private:
    Variant m_variant;
    QString m_iconName;
    QString m_ink;      ///< setInkToken's colour; empty = the variant's
    int m_iconSize = 0; ///< 0 = the icon.sm token
    Motion::Tween *m_hover; // fades the hover surface in and out
};

// A primary button with a second part that opens a menu of other ways to do the same thing
// ("Save" / "Save and sync"). The menu part has its own accessible name, and Alt+Down opens it.
class SplitButton final : public PillButton {
    Q_OBJECT
public:
    SplitButton(const QString &text, const QString &menuName, QWidget *parent = nullptr);

    // The menu the second part opens. Owned by the button.
    QMenu *menu() const { return m_menu; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    QRect labelRect() const override;

private:
    // The rectangle of the menu part, at the right end.
    QRect menuRect() const;
    void openMenu();

    QMenu *m_menu;
    QString m_menuName;
};

// A square button that is only an icon. Its tooltip is its label, so one is required; it is also
// the accessible name. A checkable one shows its checked state with the selection fill.
class IconButton final : public QToolButton {
    Q_OBJECT
public:
    IconButton(const QString &iconName, const QString &toolTip, QWidget *parent = nullptr, bool small = true);

    // Changes the icon shown, e.g. a pane toggle that shows whether its pane is open.
    void setIconName(const QString &name);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QString m_iconName;
    bool m_small;
    Motion::Tween *m_hover; // fades the hover surface in and out
};

} // namespace gitease::ui
