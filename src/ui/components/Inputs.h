#pragma once

#include <QAbstractButton>

#include "ui/theme/Motion.h"

#include <QLineEdit>
#include <QWidget>

class QTimer;

namespace gitease::ui {

// A search box painted from the theme: a search icon inside on the left, a clear button once there
// is text, Esc clears it, and an optional count of matches on the right (docs/ui/07 §3). It
// reports what was typed a moment after typing stops, so a long list is not filtered per key.
class SearchField final : public QLineEdit {
    Q_OBJECT
public:
    explicit SearchField(const QString &placeholder, QWidget *parent = nullptr);

    // Shows "12" at the right edge; a negative count hides it.
    void setMatchCount(int count);

    QSize sizeHint() const override;

signals:
    // The text, a moment after the person stopped typing (or at once when cleared).
    void searchChanged(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QTimer *m_debounce;
    int m_count = -1;
};

// Two to four options side by side, exactly one chosen, like a row of radio buttons drawn as one
// control (docs/ui/07 §3). Each option has an icon and words; below the width all the words need,
// only the icons show and the words move to the tooltip. Arrow keys move the choice.
class SegmentedToggle final : public QWidget {
    Q_OBJECT
public:
    explicit SegmentedToggle(QWidget *parent = nullptr);

    // Adds an option; returns its index. With no `iconName` the option is its words alone, which
    // then always show: give such a toggle the room its size hint asks for.
    int addOption(const QString &iconName, const QString &text);
    /// Adds a segment that turns on and off by itself, after a thin divider, independent of which
    /// option is chosen (e.g. Wireframe beside Lit / Unlit / No material); returns its index.
    int addToggle(const QString &iconName, const QString &text);
    /// Turns the toggle segment `index` on or off; signals only on a change.
    void setToggled(int index, bool on);
    bool isToggled(int index) const { return index >= 0 && index < m_options.size() && m_options[index].on; }

    void setCurrentIndex(int index);
    /// Leaves no option chosen, without a signal: what is on screen is none of them.
    void clearCurrentIndex();
    int currentIndex() const { return m_current; }

    /// Lets the options go onto two lines, words and all, when one line has no room for the words
    /// (the rail's section switch); only when two lines have none either do the words give way.
    void setWraps(bool wraps);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    bool hasHeightForWidth() const override { return m_wraps; }
    int heightForWidth(int width) const override;

signals:
    void currentIndexChanged(int index);
    /// A toggle segment (addToggle) was turned on or off.
    void toggled(int index, bool on);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    struct Option {
        QString icon;
        QString text;
        bool toggle = false; ///< independent on/off segment rather than one of the choices
        bool on = false;
    };

    // Whether the words fit next to the icons at the current width.
    bool showsWords() const;
    /// How many lines the options take at `width`: two when wrapping gives every option's words room
    /// that one line does not, else one.
    int rowsFor(int width) const;
    // The rectangle of option `index`.
    QRect segmentRect(int index) const;
    // The option under a point, or -1.
    int segmentAt(const QPoint &point) const;
    // The width one option needs with its words.
    int segmentWidthWithWords(int index) const;

    // Where the chosen option's highlight is drawn right now: sliding from where it was towards
    // the chosen option.
    QRectF highlightRect() const;

    QList<Option> m_options;
    int m_current = -1;
    int m_hovered = -1;
    bool m_wraps = false;
    Motion::Tween *m_slide;  // 0 = at m_slideFrom, 1 = on the chosen option
    QRectF m_slideFrom;
};

/// An on/off switch: a pill whose knob slides to the right, in the accent colour, when on. Checkable
/// like a check box (toggled, setChecked); its accessible name is the setting it switches.
class Switch final : public QAbstractButton {
    Q_OBJECT
public:
    explicit Switch(QWidget *parent = nullptr);
    /// A switch with `text` beside it, which also turns it on and off when clicked.
    explicit Switch(const QString &text, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    /// Fills the switch with `token` when on instead of the accent (a settings zone's colour).
    void setOnToken(const QString &token);

protected:
    void paintEvent(QPaintEvent *event) override;
    void nextCheckState() override;
    void checkStateSet() override;

private:
    Motion::Tween *m_knob; ///< 0 = off, 1 = on
    QString m_onToken = QStringLiteral("color.accent.base");
};

} // namespace gitease::ui
