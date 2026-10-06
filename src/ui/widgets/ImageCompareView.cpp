#include "ui/widgets/ImageCompareView.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QActionGroup>
#include <QHBoxLayout>
#include <QMenu>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <iterator>

namespace gitease::ui {
namespace {

constexpr int kMargin = 12;
constexpr int kHandleWidth = 3;
constexpr int kHandleGrab = 10;
constexpr qreal kMinZoom = 0.05;
constexpr qreal kMaxZoom = 16.0;

void drawCheckerboard(QPainter &painter, const QRectF &rect)
{
    const int cell = 8;
    QPixmap tile(2 * cell, 2 * cell);
    tile.fill(themeColor(QStringLiteral("color.checker.dark")));
    {
        QPainter tilePainter(&tile);
        const QColor light = themeColor(QStringLiteral("color.checker.light"));
        tilePainter.fillRect(0, 0, cell, cell, light);
        tilePainter.fillRect(cell, cell, cell, cell, light);
    }
    QBrush brush(tile);
    brush.setTransform(QTransform::fromTranslate(rect.left(), rect.top()));
    painter.fillRect(rect, brush);
}

/// Each backdrop's menu label, in ImageBackdrop::Kind order.
constexpr const char *kBackdropLabels[] = {"imageCompare.backdropGrid", "imageCompare.backdropWindow",
                                           "imageCompare.backdropWhite", "imageCompare.backdropGrey",
                                           "imageCompare.backdropBlack"};
/// Each backdrop's name in settings, in ImageBackdrop::Kind order.
constexpr const char *kBackdropNames[] = {"grid", "window", "white", "grey", "black"};

} // namespace

ImageBackdrop &ImageBackdrop::instance()
{
    static ImageBackdrop *backdrop = new ImageBackdrop;
    return *backdrop;
}

void ImageBackdrop::setKind(Kind kind)
{
    if (kind == m_kind)
        return;
    m_kind = kind;
    emit changed();
}

QString ImageBackdrop::nameOf(Kind kind)
{
    return QString::fromLatin1(kBackdropNames[int(kind)]);
}

ImageBackdrop::Kind ImageBackdrop::fromName(const QString &name)
{
    for (int i = 0; i < int(std::size(kBackdropNames)); ++i) {
        if (name == QLatin1StringView(kBackdropNames[i]))
            return Kind(i);
    }
    return Kind::Grid;
}

ImageCompareView::ImageCompareView(QWidget *parent)
    : QWidget(parent)
    , m_sideBySide(new QToolButton(this))
    , m_swipeButton(new QToolButton(this))
    , m_onion(new QToolButton(this))
    , m_backdropButton(new QToolButton(this))
{
    setMouseTracking(true);
    connect(&m_watcher, &QFutureWatcher<Decoded>::finished, this, [this] {
        const Decoded images = m_watcher.result();
        m_before.image = images.first;
        m_after.image = images.second;
        m_before.decoded = m_after.decoded = true;
        m_decoding = false;
        update();
        emit zoomChanged();
    });

    struct ButtonSetup {
        QToolButton *button;
        Mode mode;
        const char *icon;
        const char *label;
        const char *hint;
    };
    const ButtonSetup setups[] = {
        {m_sideBySide, Mode::SideBySide, "view-split", "imageCompare.sideBySide", "imageCompare.sideBySideHint"},
        {m_swipeButton, Mode::Swipe, "view-unified", "imageCompare.swipe", "imageCompare.swipeHint"},
        {m_onion, Mode::OnionSkin, "eye", "imageCompare.onionSkin", "imageCompare.onionSkinHint"},
    };
    for (const ButtonSetup &setup : setups) {
        setup.button->setIcon(themeIcon(QString::fromLatin1(setup.icon)));
        setup.button->setText(core::L(QString::fromLatin1(setup.label)));
        setup.button->setToolTip(core::L(QString::fromLatin1(setup.hint)));
        setup.button->setCheckable(true);
        setup.button->setAutoRaise(true);
        setup.button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(setup.button, &QToolButton::clicked, this, [this, mode = setup.mode] { setMode(mode); });
    }

    m_buttons = new QHBoxLayout;
    m_buttons->setContentsMargins(kMargin, themeSpace(QStringLiteral("xs")), kMargin, 0);
    m_buttons->setSpacing(themeSpace(QStringLiteral("xs")));
    m_buttons->addWidget(m_sideBySide);
    m_buttons->addWidget(m_swipeButton);
    m_buttons->addWidget(m_onion);
    m_buttons->addStretch();

    auto *backdropMenu = new QMenu(m_backdropButton);
    auto *backdropGroup = new QActionGroup(backdropMenu);
    for (int i = 0; i < int(std::size(kBackdropLabels)); ++i) {
        QAction *action = backdropMenu->addAction(core::L(QString::fromLatin1(kBackdropLabels[i])));
        action->setCheckable(true);
        backdropGroup->addAction(action);
        connect(action, &QAction::triggered, this, [i] { ImageBackdrop::instance().setKind(ImageBackdrop::Kind(i)); });
        m_backdropActions.append(action);
    }
    m_backdropButton->setIcon(themeIcon(QStringLiteral("backdrop")));
    m_backdropButton->setToolTip(core::L(QStringLiteral("imageCompare.backdropHint")));
    m_backdropButton->setAutoRaise(true);
    m_backdropButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_backdropButton->setPopupMode(QToolButton::InstantPopup);
    m_backdropButton->setMenu(backdropMenu);
    m_buttons->addWidget(m_backdropButton);
    connect(&ImageBackdrop::instance(), &ImageBackdrop::changed, this, &ImageCompareView::showBackdrop);
    showBackdrop();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(m_buttons);
    layout->addStretch(1); // the pictures are painted, not laid out

    setMode(Mode::SideBySide);
}

void ImageCompareView::showImages(const QByteArray &before, qint64 beforeSize, const QByteArray &after,
                                  qint64 afterSize, const QString &beforeTitle, const QString &afterTitle)
{
    m_beforeTitle = beforeTitle;
    m_afterTitle = afterTitle;
    m_before = {beforeSize >= 0, false, {}, beforeSize};
    m_after = {afterSize >= 0, false, {}, afterSize};
    m_decoding = true;
    resetView();
    m_watcher.setFuture(QtConcurrent::run([before, after] {
        return Decoded{QImage::fromData(before), QImage::fromData(after)};
    }));

    // Sliding one picture over another only means something when there are two of them.
    const bool both = m_before.exists && m_after.exists;
    m_swipeButton->setEnabled(both);
    m_onion->setEnabled(both);
    if (!both && m_mode != Mode::SideBySide)
        setMode(Mode::SideBySide);
    update();
}

void ImageCompareView::setMode(Mode mode)
{
    m_mode = mode;
    emit zoomChanged();
    m_sideBySide->setChecked(mode == Mode::SideBySide);
    m_swipeButton->setChecked(mode == Mode::Swipe);
    m_onion->setChecked(mode == Mode::OnionSkin);
    update();
}

void ImageCompareView::showBackdrop()
{
    const int chosen = int(ImageBackdrop::instance().kind());
    m_backdropButton->setText(m_backdropActions.at(chosen)->text());
    m_backdropActions.at(chosen)->setChecked(true);
    update();
}

void ImageCompareView::paintBackdrop(QPainter &painter, const QRect &area, const QRectF &picture, bool seeThrough) const
{
    switch (ImageBackdrop::instance().kind()) {
    case ImageBackdrop::Kind::Grid:
        if (seeThrough)
            drawCheckerboard(painter, picture);
        return;
    case ImageBackdrop::Kind::Window:
        return;
    case ImageBackdrop::Kind::White:
        painter.fillRect(area, themeColor(QStringLiteral("color.backdrop.white")));
        return;
    case ImageBackdrop::Kind::Grey:
        painter.fillRect(area, themeColor(QStringLiteral("color.backdrop.grey")));
        return;
    case ImageBackdrop::Kind::Black:
        painter.fillRect(area, themeColor(QStringLiteral("color.backdrop.black")));
        return;
    }
}

void ImageCompareView::setZoomControls(QWidget *controls)
{
    if (m_buttons->indexOf(controls) < 0)
        m_buttons->addWidget(controls);
}

void ImageCompareView::resetView()
{
    m_zoom = 0;
    m_pan = {};
    m_swipe = 0.5;
    update();
    emit zoomChanged();
}

qreal ImageCompareView::currentZoom() const
{
    const Side &reference = m_after.image.isNull() ? m_before : m_after;
    if (reference.image.isNull())
        return 0;
    if (m_zoom > 0)
        return m_zoom;
    QRect area = canvas();
    if (m_before.exists && m_after.exists && m_mode == Mode::SideBySide)
        area.setWidth((area.width() - kMargin) / 2);
    return placed(reference, area).width() / std::max(1, reference.image.width());
}

void ImageCompareView::setZoom(qreal zoom)
{
    m_zoom = zoom <= 0 ? 0 : std::clamp(zoom, kMinZoom, kMaxZoom);
    if (m_zoom == 0)
        m_pan = {};
    update();
    emit zoomChanged();
}

QRect ImageCompareView::canvas() const
{
    const int top = m_sideBySide->geometry().bottom() + themeSpace(QStringLiteral("xs"));
    return rect().adjusted(kMargin, top, -kMargin, -kMargin);
}

QRectF ImageCompareView::placed(const Side &side, const QRect &area) const
{
    if (side.image.isNull())
        return {};
    // Zoom 0 means "as big as it fits, never bigger than life size", which is where every file
    // starts. Both sides use the same number, so they stay comparable.
    QSizeF size = side.image.size();
    if (m_zoom > 0) {
        size *= m_zoom;
    } else if (size.width() > area.width() || size.height() > area.height()) {
        size.scale(area.size(), Qt::KeepAspectRatio);
    }
    QRectF placedRect(QPointF(), size);
    placedRect.moveCenter(QPointF(area.center()) + m_pan);
    return placedRect;
}

int ImageCompareView::swipeX() const
{
    const QRect area = canvas();
    return area.left() + int(area.width() * m_swipe);
}

QString ImageCompareView::caption(const QString &title, const Side &side) const
{
    QString text = title;
    if (side.decoded && !side.image.isNull())
        text += QStringLiteral("  ·  %1 × %2").arg(side.image.width()).arg(side.image.height());
    if (side.bytes >= 0)
        text += QStringLiteral("  ·  %1").arg(QLocale().formattedDataSize(side.bytes, 1, QLocale::DataSizeTraditionalFormat));
    return text;
}

void ImageCompareView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRect area = canvas();

    const bool both = m_before.exists && m_after.exists;
    if (!both) {
        paintSide(painter, area,
                  m_after.exists ? core::L(QStringLiteral("imageCompare.newPicture"))
                                 : core::L(QStringLiteral("imageCompare.deletedPicture")),
                  m_after.exists ? m_after : m_before);
        return;
    }
    if (m_mode == Mode::SideBySide) {
        const int half = (area.width() - kMargin) / 2;
        paintSide(painter, QRect(area.left(), area.top(), half, area.height()), m_beforeTitle, m_before);
        paintSide(painter, QRect(area.left() + half + kMargin, area.top(), half, area.height()), m_afterTitle, m_after);
        return;
    }
    paintOverlaid(painter, area);
}

void ImageCompareView::paintOverlaid(QPainter &painter, const QRect &area)
{
    const QFontMetrics metrics = fontMetrics();
    painter.setPen(palette().color(QPalette::WindowText));
    const QString heading = m_mode == Mode::Swipe
        ? core::L(QStringLiteral("imageCompare.swipeCaption"),
                  {{QStringLiteral("before"), m_beforeTitle}, {QStringLiteral("after"), m_afterTitle}})
        : core::L(QStringLiteral("imageCompare.onionCaption"),
                  {{QStringLiteral("before"), m_beforeTitle}, {QStringLiteral("after"), m_afterTitle}});
    painter.drawText(QRect(area.left(), area.top(), area.width(), metrics.height()),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(heading, Qt::ElideRight, area.width()));

    const QRect pictures = area.adjusted(0, metrics.height() + 6, 0, 0);
    if (m_decoding || m_before.image.isNull() || m_after.image.isNull()) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(pictures, Qt::AlignCenter,
                         m_decoding ? core::L(QStringLiteral("imageCompare.loadingPictureMore"))
                                    : core::L(QStringLiteral("imageCompare.giteaseCantShowPreviewPicture")));
        return;
    }

    const QRectF beforeRect = placed(m_before, pictures);
    const QRectF afterRect = placed(m_after, pictures);
    painter.save();
    painter.setClipRect(pictures);
    paintBackdrop(painter, pictures, beforeRect.united(afterRect),
                  m_before.image.hasAlphaChannel() || m_after.image.hasAlphaChannel());

    if (m_mode == Mode::OnionSkin) {
        // The old one underneath, the new one half-there on top: a change of a few pixels stands
        // out that nobody would find by looking from one picture to the other.
        painter.drawImage(beforeRect, m_before.image);
        painter.setOpacity(0.5);
        painter.drawImage(afterRect, m_after.image);
        painter.setOpacity(1.0);
        painter.restore();
        return;
    }

    // Swipe: the new picture everywhere, the old one to the left of the handle.
    painter.drawImage(afterRect, m_after.image);
    const int handle = std::clamp(swipeX(), pictures.left(), pictures.right());
    painter.setClipRect(QRect(pictures.left(), pictures.top(), handle - pictures.left(), pictures.height()));
    painter.drawImage(beforeRect, m_before.image);
    painter.restore();

    // The handle itself, with the two names on either side of it.
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(QStringLiteral("color.accent.base")));
    painter.drawRect(QRect(handle - kHandleWidth / 2, pictures.top(), kHandleWidth, pictures.height()));
    painter.setPen(themeColor(QStringLiteral("color.text.muted")));
    painter.drawText(QRect(pictures.left(), pictures.bottom() - metrics.height(), handle - pictures.left(), metrics.height()),
                     Qt::AlignLeft | Qt::AlignVCenter, m_beforeTitle);
    painter.drawText(QRect(handle, pictures.bottom() - metrics.height(), pictures.right() - handle, metrics.height()),
                     Qt::AlignRight | Qt::AlignVCenter, m_afterTitle);
}

void ImageCompareView::paintSide(QPainter &painter, const QRect &area, const QString &title, const Side &side) const
{
    const QFontMetrics metrics = fontMetrics();
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(area.left(), area.top(), area.width(), metrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(caption(title, side), Qt::ElideRight, area.width()));

    const QRect imageArea = area.adjusted(0, metrics.height() + 6, 0, 0);
    if (m_decoding) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(imageArea, Qt::AlignCenter, core::L(QStringLiteral("imageCompare.loadingPictureMore")));
        return;
    }
    if (side.image.isNull()) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(imageArea, Qt::AlignCenter | Qt::TextWordWrap,
                         core::L(QStringLiteral("imageCompare.giteaseCantShowPreviewPicture")));
        return;
    }

    const QRectF imageRect = placed(side, imageArea);
    painter.save();
    painter.setClipRect(imageArea);
    paintBackdrop(painter, imageArea, imageRect, side.image.hasAlphaChannel());
    painter.drawImage(imageRect, side.image);
    painter.restore();
}

void ImageCompareView::wheelEvent(QWheelEvent *event)
{
    if (m_before.image.isNull() && m_after.image.isNull()) {
        QWidget::wheelEvent(event);
        return;
    }
    // One number for both sides, so zooming keeps them comparable (docs/07).
    const QRect area = canvas();
    const Side &reference = m_after.image.isNull() ? m_before : m_after;
    if (m_zoom <= 0)
        m_zoom = placed(reference, area).width() / std::max(1, reference.image.width());
    const qreal step = event->angleDelta().y() > 0 ? 1.15 : 1 / 1.15;
    m_zoom = std::clamp(m_zoom * step, kMinZoom, kMaxZoom);
    update();
    emit zoomChanged();
    event->accept();
}

void ImageCompareView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_dragFrom = event->pos();
    m_draggingHandle = m_mode == Mode::Swipe && std::abs(event->pos().x() - swipeX()) <= kHandleGrab;
    m_panning = !m_draggingHandle;
    setCursor(m_draggingHandle ? Qt::SplitHCursor : Qt::ClosedHandCursor);
}

void ImageCompareView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_draggingHandle) {
        const QRect area = canvas();
        m_swipe = std::clamp(qreal(event->pos().x() - area.left()) / std::max(1, area.width()), 0.0, 1.0);
        update();
        return;
    }
    if (m_panning) {
        m_pan += QPointF(event->pos() - m_dragFrom);
        m_dragFrom = event->pos();
        update();
        return;
    }
    // Not dragging: the cursor says what would happen here.
    if (m_mode == Mode::Swipe && std::abs(event->pos().x() - swipeX()) <= kHandleGrab)
        setCursor(Qt::SplitHCursor);
    else
        setCursor(Qt::OpenHandCursor);
    QWidget::mouseMoveEvent(event);
}

void ImageCompareView::mouseReleaseEvent(QMouseEvent *event)
{
    m_draggingHandle = false;
    m_panning = false;
    setCursor(Qt::OpenHandCursor);
    QWidget::mouseReleaseEvent(event);
}

void ImageCompareView::mouseDoubleClickEvent(QMouseEvent *event)
{
    resetView(); // a way back that needs no explanation
    QWidget::mouseDoubleClickEvent(event);
}

void ImageCompareView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    update();
    if (m_zoom <= 0)
        emit zoomChanged();
}

} // namespace gitease::ui
