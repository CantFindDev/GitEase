#include "ui/components/ProjectBadge.h"

#include "core/local/SharedRecords.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QBuffer>
#include <QDir>
#include <QHash>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace gitease::ui {
namespace {

/// The side a project's picture is kept at; anything bigger is scaled down before it is saved.
constexpr int kPictureSide = 256;

} // namespace

core::ProjectConfig::ProjectLook shownProjectLook(const QString &root)
{
    QFile file(core::SharedRecords::settingsFile(root, QStringLiteral("config.json")));
    const QByteArray json = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    return core::ProjectConfig::shownLook(core::ProjectConfig::look(json), QFileInfo(root).fileName(),
                                          Theme::instance().avatarColorCount());
}

QPixmap projectPicture(const QString &root)
{
    static QHash<QString, std::pair<qint64, QPixmap>> pictures;
    const QString file = core::SharedRecords::settingsFile(root, QStringLiteral("project-picture.png"));
    const QFileInfo info(file);
    if (!info.isFile())
        return {};
    const qint64 stamp = info.lastModified().toMSecsSinceEpoch() * 31 + info.size();
    const auto known = pictures.constFind(file);
    if (known != pictures.constEnd() && known->first == stamp)
        return known->second;
    QPixmap picture(file);
    pictures.insert(file, {stamp, picture});
    return picture;
}

QByteArray projectPictureFromFile(const QString &file)
{
    QImage image(file);
    if (image.isNull())
        return {};
    const int side = std::min(image.width(), image.height());
    image = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
    if (side > kPictureSide)
        image = image.scaled(kPictureSide, kPictureSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

void paintProjectBadge(QPainter &painter, const QRectF &rect, const core::ProjectConfig::ProjectLook &shown, const QPixmap &picture)
{
    const Theme &theme = Theme::instance();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (shown.icon == core::ProjectConfig::kPictureIcon && !picture.isNull()) {
        painter.setClipPath(avatarShape(rect), Qt::IntersectClip);
        painter.drawPixmap(rect, picture, QRectF(picture.rect()));
        painter.restore();
        return;
    }
    if (shown.icon.isEmpty()) {
        const QPixmap capybara = capybaraPixmap(capybaraFor(shown.name), int(std::ceil(rect.width())));
        painter.setClipPath(avatarShape(rect), Qt::IntersectClip);
        painter.drawPixmap(rect, capybara, QRectF(capybara.rect()));
        painter.restore();
        return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme.avatarColor(std::max(0, shown.colorIndex)));
    painter.drawPath(avatarShape(rect));
    if (shown.icon != core::ProjectConfig::kPictureIcon && shown.icon != core::ProjectConfig::kLettersIcon) {
        const qreal inset = rect.width() * 0.2;
        const QRectF glyph = rect.adjusted(inset, inset, -inset, -inset);
        const qreal ratio = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
        const QPixmap icon = Icons::instance().pixmap(shown.icon, int(std::ceil(glyph.width() * ratio)), QStringLiteral("color.text.onAccent"));
        painter.drawPixmap(glyph, icon, QRectF(icon.rect()));
    } else {
        QFont font = themeFont(QStringLiteral("sm"));
        font.setBold(true);
        font.setPixelSize(std::max(6, int(rect.height() * 0.42)));
        painter.setFont(font);
        painter.setPen(theme.color(QStringLiteral("color.text.onAccent")));
        painter.drawText(rect, Qt::AlignCenter, core::ProjectConfig::initialsOf(shown.name));
    }
    painter.restore();
}

QPixmap projectBadgePixmap(const core::ProjectConfig::ProjectLook &shown, int side, qreal devicePixelRatio, const QPixmap &picture)
{
    QPixmap pixmap(QSize(side, side) * devicePixelRatio);
    pixmap.setDevicePixelRatio(devicePixelRatio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintProjectBadge(painter, QRectF(0, 0, side, side), shown, picture);
    painter.end();
    return pixmap;
}

} // namespace gitease::ui
