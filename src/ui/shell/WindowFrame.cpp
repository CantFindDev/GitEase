#include "ui/shell/WindowFrame.h"

#include "core/i18n/Localization.h"
#include "platform/IPlatform.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>

namespace gitease::ui {
namespace {

/// What each of the three buttons does.
enum class TitleAction { Close, Minimise, Zoom };

/// One title-bar button, a small rounded rectangle filled with its colour and carrying its symbol
/// (a line, a square or two while zoomed, a cross). The fill goes grey while the window is not the
/// active one and brightens under the pointer.
class TitleButton final : public QAbstractButton {
public:
    TitleButton(TitleAction action, QWidget *parent)
        : QAbstractButton(parent)
        , m_action(action)
    {
        setFocusPolicy(Qt::NoFocus); // Alt+F4 and the system menu (Alt+Space) cover the keyboard
        const QString name = core::L(action == TitleAction::Close      ? QStringLiteral("window.close")
                                     : action == TitleAction::Minimise ? QStringLiteral("window.minimise")
                                                                       : QStringLiteral("window.zoom"));
        setAccessibleName(name);
        setToolTip(name);
        const int height = Theme::instance().size(QStringLiteral("titleButton"), 14);
        setFixedSize(height * 3 / 2 + 2, height + 2);
        setAttribute(Qt::WA_Hover);
        m_hover = new Motion::Tween(this);
    }

    /// Fills the button as if the pointer were over it, for the zoom button whose pointer the
    /// system tracks while it shows snap layouts.
    void setHovered(bool hovered) { m_hover->animateTo(hovered ? 1.0 : 0.0); }

    /// Keeps the three in their colours, even in a window in the background, while the pointer is
    /// anywhere over the group; only the button under the pointer fills.
    void setShowingSymbol(bool showing)
    {
        m_showingSymbol = showing;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme &theme = Theme::instance();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool active = window()->isActiveWindow() || m_showingSymbol;
        const QColor hue = theme.color(!active ? QStringLiteral("color.window.inactive")
                                       : m_action == TitleAction::Close    ? QStringLiteral("color.window.close")
                                       : m_action == TitleAction::Minimise ? QStringLiteral("color.window.minimise")
                                                                           : QStringLiteral("color.window.zoom"));
        QColor fill = hue.lighter(100 + int(12 * m_hover->value()));
        if (isDown())
            fill = hue.darker(112);
        const QRectF shape = QRectF(rect()).adjusted(1, 1, -1, -1);
        const qreal radius = theme.radius(QStringLiteral("sm"));
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(shape, radius, radius);
        const QColor glyph = theme.color(QStringLiteral("color.window.glyph"));
        painter.setPen(QPen(glyph, 1.2, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);
        const QPointF c = shape.center();
        const qreal r = qRound(shape.height() * 0.27) + 0.5;
        switch (m_action) {
        case TitleAction::Close:
            painter.setPen(QPen(glyph, 1.2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(c + QPointF(-r * 0.85, -r * 0.85), c + QPointF(r * 0.85, r * 0.85));
            painter.drawLine(c + QPointF(-r * 0.85, r * 0.85), c + QPointF(r * 0.85, -r * 0.85));
            break;
        case TitleAction::Minimise:
            painter.drawLine(c + QPointF(-r, 0), c + QPointF(r, 0));
            break;
        case TitleAction::Zoom:
            if (window()->isMaximized()) {
                const qreal side = r * 1.5;
                const QRectF front(c.x() - r, c.y() - r + r * 0.5, side, side);
                painter.drawRect(front);
                painter.drawPolyline(QPolygonF({front.topLeft() + QPointF(r * 0.5, 0), front.topLeft() + QPointF(r * 0.5, -r * 0.5),
                                                front.topRight() + QPointF(r * 0.5, -r * 0.5), front.bottomRight() + QPointF(r * 0.5, -r * 0.5),
                                                front.bottomRight() + QPointF(0, -r * 0.5)}));
            } else {
                painter.drawRect(QRectF(c.x() - r * 0.9, c.y() - r * 0.9, r * 1.8, r * 1.8));
            }
            break;
        }
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate)
            update();
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
            m_hover->animateTo(event->type() == QEvent::HoverEnter ? 1.0 : 0.0);
        return QAbstractButton::event(event);
    }

private:
    TitleAction m_action;
    bool m_showingSymbol = false;
    Motion::Tween *m_hover; ///< 0 at rest, 1 with the pointer over it (brighter)
};

/// A window's title buttons together; a background window shows them in colour while the pointer is over the group.
class TitleButtons final : public QWidget {
public:
    /// @param actions The buttons to show, left to right.
    TitleButtons(QWidget *window, QWidget *parent, const QList<TitleAction> &actions)
        : QWidget(parent)
    {
        auto *row = new QHBoxLayout(this);
        const int gap = themeSpace(QStringLiteral("xs")) + 2;
        row->setContentsMargins(themeSpace(QStringLiteral("md")), 0, themeSpace(QStringLiteral("md")), 0);
        row->setSpacing(gap);
        for (const TitleAction action : actions) {
            auto *button = new TitleButton(action, this);
            m_buttons.append(button);
            if (action == TitleAction::Zoom)
                m_zoom = button;
            row->addWidget(button, 0, Qt::AlignVCenter);
            connect(button, &QAbstractButton::clicked, window, [window, action] {
                switch (action) {
                case TitleAction::Close:
                    window->close();
                    break;
                case TitleAction::Minimise:
                    window->showMinimized();
                    break;
                case TitleAction::Zoom:
                    WindowFrame::toggleZoom(window);
                    break;
                }
            });
        }
        setAttribute(Qt::WA_Hover);
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::WindowStateChange) {
            for (TitleButton *button : std::as_const(m_buttons))
                button->update();
        }
        return QWidget::eventFilter(watched, event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
            for (TitleButton *button : std::as_const(m_buttons))
                button->setShowingSymbol(event->type() == QEvent::HoverEnter);
        }
        return QWidget::event(event);
    }

public:
    /// The zoom button, which the system treats as its maximise button.
    QWidget *zoomButton() const { return m_zoom; }
    /// The pointer came onto or left the zoom button while the system tracks it.
    void setZoomHovered(bool hovered)
    {
        if (m_zoom)
            m_zoom->setHovered(hovered);
        for (TitleButton *button : std::as_const(m_buttons))
            button->setShowingSymbol(hovered);
    }

private:
    QList<TitleButton *> m_buttons;
    TitleButton *m_zoom = nullptr;
};

class DragArea;

/// Every drag area made, so the system can ask whether a point is part of a title bar.
QList<QPointer<DragArea>> &dragAreas();

/// Moves or zooms the window from presses on the empty parts of one widget.
class DragArea final : public QObject {
public:
    DragArea(QWidget *area, std::function<bool(const QPoint &)> isEmpty)
        : QObject(area)
        , m_area(area)
        , m_isEmpty(std::move(isEmpty))
    {
        area->installEventFilter(this);
        dragAreas().removeAll(nullptr);
        dragAreas().append(this);
    }

    QWidget *area() const { return m_area; }
    /// Whether `position`, in the area's own coordinates, is one of its empty parts.
    bool isEmptyAt(const QPoint &position) const { return m_isEmpty(position); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_area)
            return false;
        auto *mouse = static_cast<QMouseEvent *>(event);
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            if (mouse->button() != Qt::LeftButton || !m_isEmpty(mouse->position().toPoint()))
                return false;
            m_pressedAt = mouse->position().toPoint();
            m_pressed = true;
            return true;
        case QEvent::MouseMove:
            // The move starts once the pointer really moves, so a press alone stays a click and a
            // double-click can still zoom.
            if (!m_pressed || !(mouse->buttons() & Qt::LeftButton))
                return false;
            if ((mouse->position().toPoint() - m_pressedAt).manhattanLength() < QApplication::startDragDistance())
                return true;
            m_pressed = false;
            if (QWindow *handle = m_area->window()->windowHandle())
                handle->startSystemMove();
            return true;
        case QEvent::MouseButtonRelease:
            if (!m_pressed)
                return false;
            m_pressed = false;
            return true;
        case QEvent::MouseButtonDblClick:
            if (mouse->button() != Qt::LeftButton || !m_isEmpty(mouse->position().toPoint()))
                return false;
            m_pressed = false;
            WindowFrame::toggleZoom(m_area->window());
            return true;
        default:
            return false;
        }
    }

private:
    QPoint m_pressedAt;
    bool m_pressed = false; ///< a press on an empty part, waiting to become a move
    QWidget *m_area;
    std::function<bool(const QPoint &)> m_isEmpty;
};

QList<QPointer<DragArea>> &dragAreas()
{
    static QList<QPointer<DragArea>> areas;
    return areas;
}

} // namespace

/// The bar a framed dialog gets over its content: its title on the left and close on the right,
/// with zoom before it when the dialog asks for a maximise button.
class DialogBar final : public QWidget {
public:
    explicit DialogBar(QDialog *dialog)
        : QWidget(dialog)
        , m_title(new QLabel(dialog->windowTitle(), this))
        , m_buttons(new TitleButtons(dialog, this,
                                     dialog->windowFlags().testFlag(Qt::WindowMaximizeButtonHint)
                                         ? QList<TitleAction>{TitleAction::Zoom, TitleAction::Close}
                                         : QList<TitleAction>{TitleAction::Close}))
    {
        setObjectName(QStringLiteral("dialogBar"));
        QFont font = themeFont(QStringLiteral("sm"));
        font.setBold(true);
        m_title->setFont(font);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(themeSpace(QStringLiteral("md")), 0, 0, 0);
        row->setSpacing(themeSpace(QStringLiteral("sm")));
        row->addWidget(m_title, 1);
        row->addWidget(m_buttons, 0, Qt::AlignVCenter);
        setFixedHeight(QFontMetrics(font).height() + 2 * themeSpace(QStringLiteral("md")));
        setAutoFillBackground(true);
        setBackgroundRole(QPalette::Window);
    }

    QWidget *buttons() const { return m_buttons; }
    void setTitle(const QString &title) { m_title->setText(title); }
    /// Whether `position` (in the bar's coordinates) is an empty part that moves the window.
    bool isEmptyAt(const QPoint &position) const
    {
        const QWidget *under = childAt(position);
        return !under || under == m_title;
    }

private:
    QLabel *m_title;
    TitleButtons *m_buttons;
};

/// Watches the application for dialogs about to be shown for the first time and frames them.
class DialogFramer final : public QObject {
public:
    DialogFramer(const platform::IPlatform &platform, QObject *parent)
        : QObject(parent)
        , m_platform(platform)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *dialog = qobject_cast<QDialog *>(watched);
        if (!dialog || !dialog->isWindow())
            return false;
        if (event->type() == QEvent::Polish && !dialog->property(kFramed).toBool())
            frame(dialog);
        else if (event->type() == QEvent::Show && dialog->property(kFramed).toBool() && !dialog->property(kHooked).toBool())
            hook(dialog);
        else if (event->type() == QEvent::WindowTitleChange || event->type() == QEvent::Resize)
            place(dialog);
        return false;
    }

private:
    static constexpr const char *kFramed = "giteaseFramed";
    static constexpr const char *kHooked = "giteaseFrameHooked";

    void frame(QDialog *dialog)
    {
        dialog->setProperty(kFramed, true);
        dialog->setWindowFlag(Qt::FramelessWindowHint, true);
        auto *bar = new DialogBar(dialog);
        const QMargins margins = dialog->contentsMargins();
        dialog->setContentsMargins(margins.left() + 1, margins.top() + bar->height(), margins.right() + 1, margins.bottom() + 1);
        WindowFrame::addDragArea(bar, [bar](const QPoint &position) { return bar->isEmptyAt(position); });
        place(dialog);
    }

    void hook(QDialog *dialog)
    {
        dialog->setProperty(kHooked, true);
        auto *bar = static_cast<DialogBar *>(dialog->findChild<QWidget *>(QStringLiteral("dialogBar"), Qt::FindDirectChildrenOnly));
        if (!bar)
            return;
        place(dialog);
        WindowFrame::hookWindow(dialog, bar->buttons(), m_platform);
    }

    static void place(QDialog *dialog)
    {
        auto *bar = static_cast<DialogBar *>(dialog->findChild<QWidget *>(QStringLiteral("dialogBar"), Qt::FindDirectChildrenOnly));
        if (!bar)
            return;
        bar->setTitle(dialog->windowTitle());
        bar->setGeometry(1, 1, dialog->width() - 2, bar->height());
        bar->raise();
    }

    const platform::IPlatform &m_platform;
};

WindowFrame::WindowFrame(QWidget *window, QWidget *buttons)
    : QObject(window)
    , m_window(window)
    , m_buttons(buttons)
{
}

void WindowFrame::installOnDialogs(const platform::IPlatform &platform)
{
#ifndef Q_OS_MACOS
    static bool installed = false;
    if (installed)
        return;
    installed = true;
    qApp->installEventFilter(new DialogFramer(platform, qApp));
#else
    Q_UNUSED(platform);
#endif
}

void WindowFrame::hookWindow(QWidget *window, QWidget *buttons, const platform::IPlatform &platform)
{
    (new WindowFrame(window, buttons))->hookPlatform(platform);
}

void WindowFrame::hookPlatform(const platform::IPlatform &platform)
{
    m_window->createWinId();
    if (QWindow *handle = m_window->windowHandle())
        handle->installEventFilter(this);
    QPointer<WindowFrame> self(this);
    QPointer<QWidget> buttons(m_buttons);
    platform::CustomFrame hooks;
    hooks.hitAt = [self](const QPoint &devicePoint) {
        return self ? platform::FrameHit(self->hitAt(devicePoint)) : platform::FrameHit::Client;
    };
    hooks.maximizeHovered = [buttons](bool over) {
        if (auto *group = dynamic_cast<TitleButtons *>(buttons.data()))
            group->setZoomHovered(over);
    };
    m_native = platform.installCustomFrame(quintptr(m_window->winId()), std::move(hooks));
}

void WindowFrame::install(QMainWindow *window, const platform::IPlatform &platform)
{
    window->setWindowFlag(Qt::FramelessWindowHint, true);
    auto *buttons = new TitleButtons(window, window, {TitleAction::Minimise, TitleAction::Zoom, TitleAction::Close});
    window->menuBar()->setCornerWidget(buttons, Qt::TopRightCorner);
    addDragArea(window->menuBar(), [bar = window->menuBar()](const QPoint &position) {
        return bar->actionAt(position) == nullptr;
    });
    auto *frame = new WindowFrame(window, buttons);
    frame->hookPlatform(platform);
}

int WindowFrame::hitAt(const QPoint &devicePoint) const
{
    if (!m_window)
        return int(platform::FrameHit::Client);
    const QPoint point = (QPointF(devicePoint) / m_window->devicePixelRatioF()).toPoint();
    if (const auto *buttons = dynamic_cast<TitleButtons *>(m_buttons.data())) {
        if (const QWidget *zoom = buttons->zoomButton(); zoom && zoom->isVisible() && zoom->rect().contains(zoom->mapFrom(m_window, point)))
            return int(platform::FrameHit::MaximizeButton);
    }
    const QWidget *under = m_window->childAt(point);
    for (const QPointer<DragArea> &drag : std::as_const(dragAreas())) {
        if (!drag || drag->area()->window() != m_window || !drag->area()->isVisible() || under != drag->area())
            continue;
        const QPoint local = drag->area()->mapFrom(m_window, point);
        if (drag->area()->rect().contains(local) && drag->isEmptyAt(local))
            return int(platform::FrameHit::Caption);
    }
    return int(platform::FrameHit::Client);
}

void WindowFrame::addDragArea(QWidget *area, std::function<bool(const QPoint &)> isEmpty)
{
    if (area && area->window()->windowFlags().testFlag(Qt::FramelessWindowHint))
        new DragArea(area, std::move(isEmpty));
}

void WindowFrame::toggleZoom(QWidget *window)
{
    if (window->isMaximized())
        window->showNormal();
    else
        window->showMaximized();
}

Qt::Edges WindowFrame::edgesAt(const QPointF &position) const
{
    if (!m_window || m_window->isMaximized() || m_window->isFullScreen())
        return {};
    const qreal grip = Theme::instance().size(QStringLiteral("frameGrip"), 6);
    Qt::Edges edges;
    if (position.x() < grip)
        edges |= Qt::LeftEdge;
    if (position.x() > m_window->width() - grip)
        edges |= Qt::RightEdge;
    if (position.y() < grip)
        edges |= Qt::TopEdge;
    if (position.y() > m_window->height() - grip)
        edges |= Qt::BottomEdge;
    return edges;
}

void WindowFrame::showEdgeCursor(Qt::Edges edges)
{
    if (edges == m_cursorEdges)
        return;
    m_cursorEdges = edges;
    if (m_overrideCursor) {
        QGuiApplication::restoreOverrideCursor();
        m_overrideCursor = false;
    }
    if (!edges)
        return;
    Qt::CursorShape shape = Qt::SizeAllCursor;
    const bool horizontal = edges & (Qt::LeftEdge | Qt::RightEdge);
    const bool vertical = edges & (Qt::TopEdge | Qt::BottomEdge);
    if (horizontal && !vertical)
        shape = Qt::SizeHorCursor;
    else if (vertical && !horizontal)
        shape = Qt::SizeVerCursor;
    else if (edges == (Qt::TopEdge | Qt::LeftEdge) || edges == (Qt::BottomEdge | Qt::RightEdge))
        shape = Qt::SizeFDiagCursor;
    else
        shape = Qt::SizeBDiagCursor;
    QGuiApplication::setOverrideCursor(shape);
    m_overrideCursor = true;
}

bool WindowFrame::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_window || watched != m_window->windowHandle())
        return false;
    switch (event->type()) {
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->buttons() == Qt::NoButton && !m_native)
            showEdgeCursor(edgesAt(mouse->position()));
        break;
    }
    case QEvent::MouseButtonPress: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const Qt::Edges edges = m_native ? Qt::Edges() : edgesAt(mouse->position());
        if (mouse->button() == Qt::LeftButton && edges) {
            showEdgeCursor({});
            m_window->windowHandle()->startSystemResize(edges);
            return true;
        }
        break;
    }
    case QEvent::Leave:
        showEdgeCursor({});
        break;
    default:
        break;
    }
    return false;
}

} // namespace gitease::ui
