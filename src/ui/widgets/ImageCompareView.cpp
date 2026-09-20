#include "ui/widgets/ImageCompareView.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include <QLocale>
#include <QPainter>
#include <QtConcurrent/QtConcurrentRun>

namespace gitease::ui {
namespace {

constexpr int kMargin = 12;

void drawCheckerboard(QPainter &painter, const QRect &rect)
{
    // Shows transparency the way image editors do.
    const int cell = 8;
    painter.save();
    painter.setClipRect(rect);
    painter.fillRect(rect, themeColor(QStringLiteral("color.checker.dark")));
    for (int y = rect.top(); y < rect.bottom(); y += cell) {
        for (int x = rect.left() + ((y - rect.top()) / cell % 2) * cell; x < rect.right(); x += 2 * cell)
            painter.fillRect(x, y, cell, cell, themeColor(QStringLiteral("color.checker.light")));
    }
    painter.restore();
}

} // namespace

ImageCompareView::ImageCompareView(QWidget *parent)
    : QWidget(parent)
{
    connect(&m_watcher, &QFutureWatcher<Decoded>::finished, this, [this] {
        const Decoded images = m_watcher.result();
        m_before.image = images.first;
        m_after.image = images.second;
        m_before.decoded = m_after.decoded = true;
        m_decoding = false;
        update();
    });
}

void ImageCompareView::showImages(const QByteArray &before, qint64 beforeSize, const QByteArray &after,
                                  qint64 afterSize, const QString &beforeTitle, const QString &afterTitle)
{
    m_beforeTitle = beforeTitle;
    m_afterTitle = afterTitle;
    m_before = {beforeSize >= 0, false, {}, beforeSize};
    m_after = {afterSize >= 0, false, {}, afterSize};
    m_decoding = true;
    m_watcher.setFuture(QtConcurrent::run([before, after] {
        return Decoded{QImage::fromData(before), QImage::fromData(after)};
    }));
    update();
}

void ImageCompareView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRect area = rect().adjusted(kMargin, kMargin, -kMargin, -kMargin);

    const bool both = m_before.exists && m_after.exists;
    if (!both) {
        paintSide(painter, area, m_after.exists ? core::L(QStringLiteral("imageCompare.newPicture")) : core::L(QStringLiteral("imageCompare.deletedPicture")),
                  m_after.exists ? m_after : m_before);
        return;
    }
    const int half = (area.width() - kMargin) / 2;
    paintSide(painter, QRect(area.left(), area.top(), half, area.height()), m_beforeTitle, m_before);
    paintSide(painter, QRect(area.left() + half + kMargin, area.top(), half, area.height()), m_afterTitle, m_after);
}

void ImageCompareView::paintSide(QPainter &painter, const QRect &area, const QString &title, const Side &side) const
{
    const QFontMetrics metrics = fontMetrics();
    QString caption = title;
    if (side.decoded && !side.image.isNull())
        caption += QStringLiteral("  ·  %1 × %2").arg(side.image.width()).arg(side.image.height());
    if (side.bytes >= 0)
        caption += QStringLiteral("  ·  %1").arg(QLocale().formattedDataSize(side.bytes, 1, QLocale::DataSizeTraditionalFormat));

    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(QRect(area.left(), area.top(), area.width(), metrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(caption, Qt::ElideRight, area.width()));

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

    // Fit inside the area without enlarging small images.
    QSize target = side.image.size();
    if (target.width() > imageArea.width() || target.height() > imageArea.height())
        target.scale(imageArea.size(), Qt::KeepAspectRatio);
    const QRect imageRect(imageArea.left() + (imageArea.width() - target.width()) / 2,
                          imageArea.top() + (imageArea.height() - target.height()) / 2, target.width(), target.height());
    if (side.image.hasAlphaChannel())
        drawCheckerboard(painter, imageRect);
    painter.drawImage(imageRect, side.image);
}

} // namespace gitease::ui
