#include "ui/preview/SurfaceMap.h"
#include "core/preview/UnityMaterial.h"

#include <QFileInfo>
#include <QImageReader>

#include <algorithm>

namespace gitease::ui::SurfaceMap {
namespace {

// Big enough for any texture a person looks at in the viewer; bigger ones are scaled down.
constexpr int kLargest = 2048;

/// The texture `texture` read from its file, or null for none or one Qt cannot read.
QImage read(const core::UnityTexture &texture, const QHash<QString, QString> &assets)
{
    const QString file = assets.value(texture.guid);
    if (texture.guid.isEmpty() || file.isEmpty() || !QFileInfo::exists(file))
        return {};
    QImageReader reader(file);
    reader.setAutoTransform(false);
    QImage image = reader.read();
    return image.isNull() ? image : image.convertToFormat(QImage::Format_ARGB32);
}

/// `image` at `size`, so every map is read at the same spot.
QImage sized(const QImage &image, QSize size)
{
    return image.isNull() || image.size() == size ? image : image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

/// `low + (high - low) * value`, for a channel from 0 to 255.
double between(QPointF range, int value)
{
    return range.x() + (range.y() - range.x()) * value / 255.0;
}

} // namespace

bool needed(const core::UnityMaterial &material)
{
    return !material.metallicMap.guid.isEmpty() || !material.occlusionMap.guid.isEmpty()
           || (material.smoothnessFromBaseAlpha && !material.baseMap.guid.isEmpty());
}

QImage make(const core::UnityMaterial &material, const QHash<QString, QString> &assets)
{
    if (!needed(material))
        return {};
    QImage mask = read(material.metallicMap, assets);
    QImage occlusion = read(material.occlusionMap, assets);
    QImage base = material.smoothnessFromBaseAlpha ? read(material.baseMap, assets) : QImage();
    QSize size;
    for (const QImage *image : {&mask, &occlusion, &base}) {
        if (!image->isNull())
            size = size.expandedTo(image->size());
    }
    if (size.isEmpty())
        return {};
    size = size.boundedTo(QSize(kLargest, kLargest));
    mask = sized(mask, size);
    occlusion = sized(occlusion, size);
    base = sized(base, size);

    QImage out(size, QImage::Format_RGB32);
    const int metallicFallback = int(std::lround(material.metallic * 255));
    const int roughnessFallback = int(std::lround((1.0 - material.smoothness) * 255));
    for (int y = 0; y < size.height(); ++y) {
        const auto *maskLine = mask.isNull() ? nullptr : reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        const auto *occlusionLine = occlusion.isNull() ? nullptr : reinterpret_cast<const QRgb *>(occlusion.constScanLine(y));
        const auto *baseLine = base.isNull() ? nullptr : reinterpret_cast<const QRgb *>(base.constScanLine(y));
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            int metallic = metallicFallback;
            int roughness = roughnessFallback;
            int ao = 255;
            if (maskLine) {
                metallic = int(std::lround(std::clamp(between(material.metallicRange, qRed(maskLine[x])), 0.0, 1.0) * 255));
                if (material.maskSmoothness)
                    roughness = int(std::lround((1.0 - std::clamp(between(material.smoothnessRange, qAlpha(maskLine[x])), 0.0, 1.0)) * 255));
                if (material.maskOcclusion)
                    ao = int(std::lround(std::clamp(between(material.occlusionRange, qGreen(maskLine[x])), 0.0, 1.0) * 255));
            }
            if (baseLine)
                roughness = int(std::lround((1.0 - std::clamp(between(material.smoothnessRange, qAlpha(baseLine[x])), 0.0, 1.0)) * 255));
            if (occlusionLine)
                ao = int(std::lround(std::clamp(between(material.occlusionRange, qGreen(occlusionLine[x])), 0.0, 1.0) * 255));
            line[x] = qRgb(metallic, roughness, ao);
        }
    }
    return out;
}

} // namespace gitease::ui::SurfaceMap
