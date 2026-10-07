#pragma once

#include <QObject>
#include <QPointer>

#include <functional>

class QDialog;
class QMainWindow;
class QWidget;

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

/// GitEase's own title bar (the owner's request, 2026-09-30): the system frame is replaced by
/// minimise / zoom / close buttons, coloured rounded rectangles, on the right of the menu bar; the empty parts of the
/// bars move the window (with the system's snapping) and zoom it on a double-click, and every edge
/// resizes it. Where the platform keeps its own title bar (macOS) nothing changes.
class WindowFrame final : public QObject {
    Q_OBJECT
public:
    /// Gives `window` the custom frame. Call before the window is first shown. Where `platform`
    /// can, the system itself moves (live), snaps and resizes the window and offers snap layouts on
    /// the zoom button; elsewhere the bars start the system's move and the edges its resize.
    static void install(QMainWindow *window, const platform::IPlatform &platform);

    /// Gives every dialog from now on the same frame: a bar with its title and the three buttons
    /// over its content. Where the platform keeps its own title bars (macOS) nothing changes.
    static void installOnDialogs(const platform::IPlatform &platform);
    /// Hands a frameless `window`, whose title buttons are `buttons`, to the platform's own moving,
    /// snapping and resizing; for windows that draw their own bar (framed dialogs).
    static void hookWindow(QWidget *window, QWidget *buttons, const platform::IPlatform &platform);

    /// Lets a press on the empty parts of `area` move `area`'s window, and a double-click zoom it;
    /// `isEmpty` says, in `area`'s coordinates, which parts are empty.
    static void addDragArea(QWidget *area, std::function<bool(const QPoint &)> isEmpty);

    /// Zooms the window to fill the screen, or back.
    static void toggleZoom(QWidget *window);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    WindowFrame(QWidget *window, QWidget *buttons);
    /// Hands the window to the platform's own moving and resizing, once it has a native handle.
    void hookPlatform(const platform::IPlatform &platform);
    /// What is under a point of the window, in device pixels from its top-left, for the system.
    int hitAt(const QPoint &devicePoint) const;
    /// Which edges a point in window coordinates is on, for resizing; none while zoomed.
    Qt::Edges edgesAt(const QPointF &position) const;
    /// Shows the resize arrows while the pointer is on an edge, and the widgets' own pointer elsewhere.
    void showEdgeCursor(Qt::Edges edges);

    QPointer<QWidget> m_window;
    QPointer<QWidget> m_buttons; ///< the three title buttons (a TitleButtons)
    Qt::Edges m_cursorEdges;
    bool m_overrideCursor = false;
    bool m_native = false; ///< the system handles moving and resizing (installCustomFrame)
};

} // namespace gitease::ui
