#pragma once

#include <QFrame>
#include <QPixmap>

#include <functional>
#include <QPointer>

class QPainter;
class QPropertyAnimation;

class QToolButton;
class QVBoxLayout;

namespace gitease::ui {

// A panel that floats over a canvas, like the inspector windows in a node-graph editor: a raised,
// rounded body with a soft shadow, a title and a close button. It keeps itself to one side of its
// parent and resizes with it, so the canvas underneath stays the whole screen (docs/ui/05 §5).
class FloatingPanel final : public QFrame {
    Q_OBJECT
public:
    // `parent` is the widget the panel floats over; the panel follows its size.
    explicit FloatingPanel(const QString &title, QWidget *parent);

    // Where the panel's own content goes.
    QVBoxLayout *contentLayout() const { return m_content; }

    // Shows the panel on its side of the parent, on top of everything else there.
    void showPanel();
    // Slides the panel back out of view, hides it and reports closed(). Does nothing while hidden.
    void hidePanel();

    /// The part of the parent the panel's body hides completely, in the parent's coordinates; empty
    /// while hidden. A canvas underneath can skip repainting it.
    QRect coveredRect() const;

signals:
    // The close button or Esc was pressed; the panel has already hidden itself.
    void closed();
    /// coveredRect() changed: the panel moved, resized, appeared or went away.
    void coverChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    // Puts the panel against the parent's right edge at the width the parent's size allows.
    void place();
    // Moves the panel from `from` to `to` along the top edge, then runs `done`.
    void slide(int from, int to, std::function<void()> done);

    QPointer<QPropertyAnimation> m_slide;

    /// Draws the shadow and the raised body over the whole panel.
    void paintBackground(QPainter &painter) const;

    // How much room around the body is kept for the painted shadow.
    int shadowMargin() const;

    QVBoxLayout *m_content;
    QToolButton *m_close;
    /// The shadow and body drawn once per size and theme; a repaint copies only what it needs.
    QPixmap m_background;
};

} // namespace gitease::ui
