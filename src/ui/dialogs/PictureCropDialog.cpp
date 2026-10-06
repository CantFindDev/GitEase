#include "ui/dialogs/PictureCropDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>

namespace gitease::ui {
namespace {

/// The zoom slider's range, in hundredths: 1× (the picture just covers the square) to 5×.
constexpr int kZoomMin = 100;
constexpr int kZoomMax = 500;

} // namespace

/// The picture under the kept area (a rounded square, as pictures are shown): dragged to move, zoomed
/// from outside. Keeps the picture covering the whole square, so it never shows an empty corner.
class CropCanvas final : public QWidget {
public:
    CropCanvas(const QImage &image, QWidget *parent)
        : QWidget(parent)
        , m_image(image)
    {
        setCursor(Qt::OpenHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(core::L(QStringLiteral("profile.cropArea")));
        setAccessibleDescription(core::L(QStringLiteral("profile.cropHint")));
        connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
    }

    std::function<void(int steps)> onWheel;

    /// Zooms to `zoom` (1 = covering the square), keeping the middle of the window where it is.
    void setZoom(double zoom)
    {
        const QPointF middle = toImage(QRectF(rect()).center());
        m_zoom = zoom;
        centreOn(middle);
    }

    /// The square in the window, in the picture's own pixels.
    QRectF sourceRect() const
    {
        const QPointF topLeft = toImage(QRectF(pictureArea()).topLeft());
        const double side = pictureArea().width() / scale();
        return {topLeft.x(), topLeft.y(), side, side};
    }

    /// The square in the window, rendered `side` wide.
    QPixmap render(int side) const
    {
        QPixmap out(side, side);
        out.fill(Qt::transparent);
        QPainter painter(&out);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const double scale = double(side) / pictureArea().width();
        const QRectF source = imageRect();
        painter.drawImage(QRectF((source.x() - pictureArea().x()) * scale, (source.y() - pictureArea().y()) * scale, source.width() * scale,
                                 source.height() * scale),
                          m_image);
        return out;
    }

protected:
    void resizeEvent(QResizeEvent *) override { centreOn(m_centre.isNull() ? QPointF(m_image.width() / 2.0, m_image.height() / 2.0) : m_centre); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.fillRect(rect(), themeColor(QStringLiteral("color.bg.canvas")));
        painter.drawImage(imageRect(), m_image);
        // Everything outside the picture's rounded square is dimmed: that part won't be seen.
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        const QPainterPath kept = avatarShape(QRectF(pictureArea()));
        QColor shade = themeColor(QStringLiteral("color.bg.base"));
        shade.setAlphaF(Theme::instance().alpha(QStringLiteral("alpha.cropShade"), 0.7));
        painter.fillPath(outside.subtracted(kept), shade);
        painter.setPen(QPen(themeColor(QStringLiteral("color.text.primary")), Theme::instance().size(QStringLiteral("cropOutline"), 2)));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(kept);
        // Reached with the keyboard: the usual ring round the whole area (the arrow keys move the picture).
        if (hasFocus() && QWidget::window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            const qreal ring = Theme::instance().size(QStringLiteral("focusRing"), 2);
            paintFocusRing(painter, QRectF(rect()).adjusted(ring, ring, -ring, -ring), themeRadius(QStringLiteral("sm")));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_dragFrom = event->position();
        m_dragCentre = m_centre;
        setCursor(Qt::ClosedHandCursor);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton))
            return;
        const QPointF moved = (event->position() - m_dragFrom) / scale();
        centreOn(m_dragCentre - moved);
    }

    void mouseReleaseEvent(QMouseEvent *) override { setCursor(Qt::OpenHandCursor); }

    void wheelEvent(QWheelEvent *event) override
    {
        if (onWheel)
            onWheel(event->angleDelta().y() / 120);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        // Arrow keys move it a little, for people without a mouse.
        const double step = 10 / scale();
        QPointF centre = m_centre;
        switch (event->key()) {
        case Qt::Key_Left: centre.rx() += step; break;
        case Qt::Key_Right: centre.rx() -= step; break;
        case Qt::Key_Up: centre.ry() += step; break;
        case Qt::Key_Down: centre.ry() -= step; break;
        default: QWidget::keyPressEvent(event); return;
        }
        centreOn(centre);
    }

private:
    /// The kept area: the largest square in the middle, with a small margin, drawn as the picture's shape.
    QRect pictureArea() const
    {
        const int side = std::min(width(), height()) - 2 * themeSpace(QStringLiteral("md"));
        return {(width() - side) / 2, (height() - side) / 2, side, side};
    }

    /// Screen pixels per picture pixel.
    double scale() const { return pictureArea().width() / double(std::min(m_image.width(), m_image.height())) * m_zoom; }

    /// Where the picture is drawn.
    QRectF imageRect() const
    {
        const QPointF middle = QRectF(pictureArea()).center();
        return {middle.x() - m_centre.x() * scale(), middle.y() - m_centre.y() * scale(), m_image.width() * scale(), m_image.height() * scale()};
    }

    QPointF toImage(const QPointF &point) const
    {
        const QRectF shown = imageRect();
        return {(point.x() - shown.x()) / scale(), (point.y() - shown.y()) / scale()};
    }

    /// Puts picture point `centre` in the middle of the window, as near as the picture still covering it allows.
    void centreOn(const QPointF &centre)
    {
        const double half = pictureArea().width() / 2.0 / scale();
        m_centre = {std::clamp(centre.x(), half, std::max(half, m_image.width() - half)),
                    std::clamp(centre.y(), half, std::max(half, m_image.height() - half))};
        update();
    }

    QImage m_image;
    double m_zoom = 1.0;
    QPointF m_centre;
    QPointF m_dragFrom;
    QPointF m_dragCentre;
};

PictureCropDialog::PictureCropDialog(const QImage &image, int side, QWidget *parent)
    : QDialog(parent)
    , m_canvas(new CropCanvas(image, this))
    , m_zoom(new QSlider(Qt::Horizontal, this))
    , m_side(side)
{
    setWindowTitle(core::L(QStringLiteral("profile.cropTitle")));
    auto *hint = new QLabel(core::L(QStringLiteral("profile.cropHint")), this);
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    const int area = Theme::instance().size(QStringLiteral("cropArea"), 360);
    m_canvas->setMinimumSize(area, area);
    m_zoom->setRange(kZoomMin, kZoomMax);
    m_zoom->setValue(kZoomMin);
    m_zoom->setToolTip(core::L(QStringLiteral("profile.cropZoom")));
    m_zoom->setAccessibleName(core::L(QStringLiteral("profile.cropZoom")));
    connect(m_zoom, &QSlider::valueChanged, this, [this](int value) { m_canvas->setZoom(value / 100.0); });
    m_canvas->onWheel = [this](int steps) { m_zoom->setValue(m_zoom->value() + steps * 20); };

    auto *zoomLine = new QHBoxLayout;
    zoomLine->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *small = new QLabel(this);
    small->setPixmap(themeIconPixmap(QStringLiteral("file-image"), Theme::instance().size(QStringLiteral("icon.sm"), 16), QStringLiteral("color.text.muted")));
    auto *large = new QLabel(this);
    large->setPixmap(themeIconPixmap(QStringLiteral("file-image"), Theme::instance().size(QStringLiteral("icon.md"), 20), QStringLiteral("color.text.muted")));
    small->setAccessibleName(core::L(QStringLiteral("profile.cropZoomOut")));
    large->setAccessibleName(core::L(QStringLiteral("profile.cropZoomIn")));
    zoomLine->addWidget(small);
    zoomLine->addWidget(m_zoom, 1);
    zoomLine->addWidget(large);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("profile.cropUse")));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(hint);
    layout->addWidget(m_canvas, 1);
    layout->addLayout(zoomLine);
    layout->addWidget(buttons);
    resize(sizeHint().expandedTo(QSize(440, 0)));
    m_canvas->setFocus();
}

QPixmap PictureCropDialog::result() const
{
    return m_canvas->render(m_side);
}

QRectF PictureCropDialog::sourceRect() const
{
    return m_canvas->sourceRect();
}

QPixmap PictureCropDialog::crop(const QImage &image, int side, QWidget *parent)
{
    if (image.isNull())
        return {};
    PictureCropDialog dialog(image, side, parent);
    return dialog.exec() == QDialog::Accepted ? dialog.result() : QPixmap();
}

} // namespace gitease::ui
