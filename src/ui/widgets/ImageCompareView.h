#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QPointF>
#include <QWidget>

class QAction;
class QHBoxLayout;
class QToolButton;

namespace gitease::ui {

/// What shows behind pictures in every image view: one choice for the whole app, kept in settings.
class ImageBackdrop final : public QObject {
    Q_OBJECT
public:
    /// The backdrops on offer; Grid shows see-through parts the way image editors do.
    enum class Kind { Grid, Window, White, Grey, Black };

    static ImageBackdrop &instance();

    Kind kind() const { return m_kind; }
    /// Changes the backdrop in every view; signals only on a change.
    void setKind(Kind kind);
    /// The kind's name as settings store it.
    static QString nameOf(Kind kind);
    /// The kind stored under `name`; an unknown or empty name is Grid.
    static Kind fromName(const QString &name);

signals:
    void changed();

private:
    Kind m_kind = Kind::Grid;
};

// Two pictures compared: side by side, one sliding over the other, or one faded through the other
// (docs/07). Zoom and pan are shared by both sides, so the same corner of both is always on screen.
// Images are decoded off the UI thread.
class ImageCompareView final : public QWidget {
    Q_OBJECT
public:
    // How the two pictures are put together.
    enum class Mode {
        SideBySide, // the two of them next to each other
        Swipe,      // one over the other, with a handle to drag across
        OnionSkin,  // one faded through the other
    };

    explicit ImageCompareView(QWidget *parent = nullptr);

    // Empty data means that side doesn't exist (new or deleted file). Sizes are in bytes, -1 = absent.
    void showImages(const QByteArray &before, qint64 beforeSize, const QByteArray &after, qint64 afterSize,
                    const QString &beforeTitle, const QString &afterTitle);

    /// The scale the pictures are drawn at now (1 = one picture pixel per screen pixel), 0 while
    /// there is no picture yet.
    qreal currentZoom() const;
    /// Draws the pictures at `zoom`; 0 fits them to the space again.
    void setZoom(qreal zoom);
    /// Puts the Viewer's shared zoom controls at the right end of this view's toolbar.
    void setZoomControls(QWidget *controls);
    /// Whether the picture keeps fitting itself to its space (no zoom of its own chosen).
    bool isFitting() const { return m_zoom <= 0; }

signals:
    /// currentZoom() changed: a new picture, the wheel, a double-click or a resize.
    void zoomChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Side {
        bool exists = false;
        bool decoded = false;
        QImage image;
        qint64 bytes = -1;
    };
    using Decoded = std::pair<QImage, QImage>;

    void setMode(Mode mode);
    // Shows the chosen backdrop's name on its button and ticks it in the menu.
    void showBackdrop();
    // Paints the chosen backdrop: a solid one over `area`, the grid only under a see-through `picture`.
    void paintBackdrop(QPainter &painter, const QRect &area, const QRectF &picture, bool seeThrough) const;
    // Shows both pictures whole again, at the size that fits.
    void resetView();
    // Where the pictures are drawn, under the row of buttons.
    QRect canvas() const;
    // Where one picture lands inside `area` at the current zoom and pan.
    QRectF placed(const Side &side, const QRect &area) const;
    // The line the swipe handle sits on, in widget coordinates.
    int swipeX() const;

    void paintSide(QPainter &painter, const QRect &area, const QString &title, const Side &side) const;
    void paintOverlaid(QPainter &painter, const QRect &area);
    QString caption(const QString &title, const Side &side) const;

    Side m_before;
    Side m_after;
    Mode m_mode = Mode::SideBySide;
    bool m_decoding = false;
    QString m_beforeTitle;
    QString m_afterTitle;

    qreal m_zoom = 0;          // 0 = fit the picture to the space it has
    QPointF m_pan;             // how far the person has dragged, in widget pixels
    qreal m_swipe = 0.5;       // where the swipe line sits, 0..1 across the picture
    bool m_draggingHandle = false;
    bool m_panning = false;
    QPoint m_dragFrom;

    QToolButton *m_sideBySide;
    QToolButton *m_swipeButton;
    QToolButton *m_onion;
    QToolButton *m_backdropButton;
    QList<QAction *> m_backdropActions; ///< in ImageBackdrop::Kind order
    QHBoxLayout *m_buttons; ///< the mode buttons, then the zoom controls the Viewer lends it

    QFutureWatcher<Decoded> m_watcher; // setFuture() drops results of a superseded decode
};

} // namespace gitease::ui
