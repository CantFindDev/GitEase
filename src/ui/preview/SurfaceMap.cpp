#include "ui/preview/SurfaceMap.h"
#include "core/preview/UnityMaterial.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>
#include <cmath>

namespace gitease::ui::SurfaceMap {
namespace {

// Big enough for any texture a person looks at in the viewer; bigger ones are scaled down.
constexpr int kLargest = 2048;

/// One pixel's channels from 0 to 1.
struct Texel {
    double r = 1.0;
    double g = 1.0;
    double b = 1.0;
    double a = 1.0;
    /// Channel `index`: 0 red .. 3 alpha.
    double operator[](int index) const { return index == 0 ? r : index == 1 ? g : index == 2 ? b : a; }
};

/// A texture's picture and how it sits on the base map: a point t of the base map's space is
/// t * scale + offset in this picture's own.
struct Layer {
    QImage image;
    QPointF scale{1.0, 1.0};
    QPointF offset{0.0, 0.0};
    core::UnityTextureImport import;

    bool isNull() const { return image.isNull(); }

    /// The picture at the point `t` of the base map's space (u to the right, v up), read between
    /// its pixels and repeated past its edges like a tiled texture; `shift` moves the point by
    /// whole pixels of this picture.
    Texel at(QPointF t, QPointF shift = {}) const
    {
        const double u = t.x() * scale.x() + offset.x();
        const double v = t.y() * scale.y() + offset.y();
        const int w = image.width();
        const int h = image.height();
        const double px = (u - std::floor(u)) * w - 0.5 + shift.x();
        const double py = (1.0 - (v - std::floor(v))) * h - 0.5 - shift.y();
        const int x0 = int(std::floor(px));
        const int y0 = int(std::floor(py));
        const double fx = px - x0;
        const double fy = py - y0;
        const auto pixel = [&](int x, int y) {
            return reinterpret_cast<const QRgb *>(image.constScanLine(((y % h) + h) % h))[((x % w) + w) % w];
        };
        const QRgb p00 = pixel(x0, y0), p10 = pixel(x0 + 1, y0), p01 = pixel(x0, y0 + 1), p11 = pixel(x0 + 1, y0 + 1);
        const auto mix = [&](int (*channel)(QRgb)) {
            const double top = channel(p00) * (1 - fx) + channel(p10) * fx;
            const double bottom = channel(p01) * (1 - fx) + channel(p11) * fx;
            return (top * (1 - fy) + bottom * fy) / 255.0;
        };
        return {mix(qRed), mix(qGreen), mix(qBlue), mix(qAlpha)};
    }

    /// How big a picture in the base map's space must be to show this one at its own resolution.
    QSize sizeInBase() const
    {
        // A detail tiled eight times across the base map needs eight times its own width.
        const auto times = [](double s) { return std::min(std::abs(s), 64.0); };
        return {int(std::ceil(image.width() * times(scale.x()))), int(std::ceil(image.height() * times(scale.y())))};
    }
};

/// The texture `texture` read from its file, with how its .meta imports it, or null for none or
/// one Qt cannot read.
Layer read(const core::UnityTexture &texture, const QHash<QString, QString> &assets)
{
    const QString file = assets.value(texture.guid);
    if (texture.guid.isEmpty() || file.isEmpty() || !QFileInfo::exists(file))
        return {};
    QImageReader reader(file);
    reader.setAutoTransform(false);
    QImage image = reader.read();
    if (image.isNull())
        return {};
    // Wide pictures are read smaller: the viewer never shows more.
    if (image.width() > kLargest || image.height() > kLargest)
        image = image.scaled(QSize(kLargest, kLargest), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    Layer layer;
    layer.image = image.convertToFormat(QImage::Format_ARGB32);
    if (QFile meta(file + QStringLiteral(".meta")); meta.open(QIODevice::ReadOnly))
        layer.import = core::UnityMaterials::textureImport(meta.readAll());
    return layer;
}

/// `texture` read and placed on the base map of `material`: its own tiling against the base
/// map's (or on top of it, for HDRP's linked details).
Layer readOver(const core::UnityMaterial &material, const core::UnityTexture &texture, bool followsBase,
               const QHash<QString, QString> &assets)
{
    Layer layer = read(texture, assets);
    if (layer.isNull())
        return layer;
    if (followsBase) {
        layer.scale = texture.scale;
        layer.offset = texture.offset;
        return layer;
    }
    // A point t of the base map is (t - base offset) / base scale on the model.
    const QPointF bs = material.baseMap.scale;
    const QPointF bo = material.baseMap.offset;
    const double sx = bs.x() == 0 ? 1 : bs.x();
    const double sy = bs.y() == 0 ? 1 : bs.y();
    layer.scale = {texture.scale.x() / sx, texture.scale.y() / sy};
    layer.offset = {texture.offset.x() - bo.x() * layer.scale.x(), texture.offset.y() - bo.y() * layer.scale.y()};
    return layer;
}

/// The size a picture of all `layers` needs, as big as the most detailed of them but no bigger
/// than kLargest; empty when none could be read.
QSize sizeFor(std::initializer_list<const Layer *> layers)
{
    QSize size;
    for (const Layer *layer : layers) {
        if (!layer->isNull())
            size = size.expandedTo(layer->sizeInBase());
    }
    return size.isEmpty() ? size : size.boundedTo(QSize(kLargest, kLargest)).expandedTo(QSize(1, 1));
}

/// The point of the base map's space at the middle of pixel (x, y) of a picture of `size`.
QPointF pointOf(int x, int y, QSize size)
{
    return {(x + 0.5) / size.width(), 1.0 - (y + 0.5) / size.height()};
}

/// `low + (high - low) * value`, for a channel from 0 to 1.
double between(QPointF range, double value)
{
    return range.x() + (range.y() - range.x()) * value;
}

/// 0..1 as a channel from 0 to 255.
int channel(double value)
{
    return int(std::lround(std::clamp(value, 0.0, 1.0) * 255));
}

/// How much detail shows at `t`: the mask's channel, or everywhere without a mask.
double detailMask(const core::UnityMaterial &material, const Layer &mask, QPointF t)
{
    return mask.isNull() ? 1.0 : mask.at(t)[material.detailMaskChannel];
}

/// sRGB from 0 to 1 as light, and back: HDRP lays its details over the light.
double toLinear(double c)
{
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
double toSrgb(double c)
{
    c = std::clamp(c, 0.0, 1.0);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
}

/// A direction, made one long.
struct Normal {
    double x = 0.0;
    double y = 0.0;
    double z = 1.0;
    Normal unit() const
    {
        const double length = std::sqrt(x * x + y * y + z * z);
        return length > 0 ? Normal{x / length, y / length, z / length} : Normal{};
    }
};

/// The normal `layer` gives at `t`, as Unity unpacks it: red and green (or, for HDRP's detail
/// map, alpha and green) from -1 to 1 with x and y scaled by `strength`; a greyscale picture
/// Unity turns into a normal map is read as heights.
Normal normalAt(const Layer &layer, QPointF t, double strength, bool alphaGreen = false)
{
    if (layer.import.fromGreyscale) {
        const auto height = [&](QPointF shift) {
            const Texel p = layer.at(t, shift);
            return 0.299 * p.r + 0.587 * p.g + 0.114 * p.b;
        };
        // Across two pixels; Unity's bumpiness runs 0 to 0.3.
        const double k = layer.import.bumpiness * 40 * strength;
        const double dx = height({1, 0}) - height({-1, 0});
        const double dy = height({0, 1}) - height({0, -1});
        return Normal{-dx * k, -dy * k, 1}.unit();
    }
    const Texel p = layer.at(t);
    double x = (alphaGreen ? p.a : p.r) * 2 - 1;
    double y = p.g * 2 - 1;
    if (layer.import.flipGreen)
        y = -y;
    x *= strength;
    y *= strength;
    return Normal{x, y, std::sqrt(std::max(0.0, 1.0 - std::min(1.0, x * x + y * y)))}.unit();
}

} // namespace

bool needed(const core::UnityMaterial &material)
{
    return !material.metallicMap.guid.isEmpty() || !material.occlusionMap.guid.isEmpty()
           || (material.smoothnessFromBaseAlpha && !material.baseMap.guid.isEmpty())
           || (material.specularSmoothness && !material.specularMap.guid.isEmpty())
           || !material.detailAlbedoMap.guid.isEmpty() || !material.detailNormalMap.guid.isEmpty()
           || !material.normalMap.guid.isEmpty();
}

QImage make(const core::UnityMaterial &material, const QHash<QString, QString> &assets)
{
    const bool fromBase = material.smoothnessFromBaseAlpha && !material.baseMap.guid.isEmpty();
    const bool fromSpecular = material.specularSmoothness && !material.specularMap.guid.isEmpty();
    if (material.metallicMap.guid.isEmpty() && material.occlusionMap.guid.isEmpty() && !fromBase && !fromSpecular
        && !material.hdrpDetail)
        return {};
    const Layer mask = read(material.metallicMap, assets);
    const Layer occlusion = read(material.occlusionMap, assets);
    const Layer base = fromBase ? read(material.baseMap, assets) : Layer();
    const Layer specular = fromSpecular ? read(material.specularMap, assets) : Layer();
    const Layer detail = material.hdrpDetail ? readOver(material, material.detailAlbedoMap, material.detailFollowsBase, assets) : Layer();
    const Layer detailMasks = detail.isNull() ? Layer() : read(material.detailMask, assets);
    QSize size = sizeFor({&mask, &occlusion, &base, &specular});
    if (!detail.isNull())
        size = sizeFor({&mask, &occlusion, &base, &specular, &detail});
    if (size.isEmpty())
        return {};

    QImage out(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            const QPointF t = pointOf(x, y, size);
            double metallic = material.specular ? 0.0 : material.metallic;
            double smoothness = material.smoothness;
            double ao = 1.0;
            if (!mask.isNull()) {
                const Texel m = mask.at(t);
                if (!material.specular)
                    metallic = between(material.metallicRange, m.r);
                if (material.maskSmoothness)
                    smoothness = between(material.smoothnessRange, m.a);
                if (material.maskOcclusion)
                    ao = between(material.occlusionRange, m.g);
            }
            if (!specular.isNull())
                smoothness = between(material.smoothnessRange, specular.at(t).a);
            if (!base.isNull())
                smoothness = between(material.smoothnessRange, base.at(t).a);
            if (!occlusion.isNull())
                ao = between(material.occlusionRange, occlusion.at(t).g);
            if (!detail.isNull()) {
                // HDRP: the detail's blue from -1 to 1 pulls the smoothness to 0 or 1.
                const double pull = detail.at(t).b * 2 - 1;
                const double speed = std::clamp(std::abs(pull) * material.detailSmoothnessScale, 0.0, 1.0);
                const double overlay = smoothness + ((pull < 0 ? 0.0 : 1.0) - smoothness) * speed;
                smoothness += (std::clamp(overlay, 0.0, 1.0) - smoothness) * detailMask(material, detailMasks, t);
            }
            smoothness = std::clamp(smoothness, 0.0, 1.0);
            line[x] = qRgb(channel(metallic), channel(material.specular ? smoothness : 1.0 - smoothness), channel(ao));
        }
    }
    return out;
}

QImage base(const core::UnityMaterial &material, const QHash<QString, QString> &assets)
{
    if (material.detailAlbedoMap.guid.isEmpty())
        return {};
    const Layer detail = readOver(material, material.detailAlbedoMap, material.detailFollowsBase, assets);
    if (detail.isNull())
        return {};
    const Layer picture = read(material.baseMap, assets);
    const Layer mask = read(material.detailMask, assets);
    const QSize size = sizeFor({&picture, &detail});

    QImage out(size, QImage::Format_ARGB32);
    const double scale = material.detailAlbedoScale;
    for (int y = 0; y < size.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            const QPointF t = pointOf(x, y, size);
            const Texel b = picture.isNull() ? Texel() : picture.at(t);
            const Texel d = detail.at(t);
            const double amount = detailMask(material, mask, t);
            double rgb[3] = {b.r, b.g, b.b};
            if (material.hdrpDetail) {
                // HDRP: the detail's grey from -1 to 1 pulls the colour toward black or white.
                const double pull = d.r * 2 - 1;
                const double speed = std::clamp(std::abs(pull) * scale, 0.0, 1.0);
                for (double &c : rgb) {
                    const double light = toLinear(c);
                    double overlay = std::sqrt(light) + ((pull < 0 ? 0.0 : 1.0) - std::sqrt(light)) * speed * speed;
                    overlay = std::clamp(overlay * overlay, 0.0, 1.0);
                    c = toSrgb(light + (overlay - light) * amount);
                }
            } else {
                // Built-in and URP: twice the detail, so middle grey leaves the colour as it is.
                const double d3[3] = {d.r, d.g, d.b};
                for (int i = 0; i < 3; ++i)
                    rgb[i] *= 1.0 + (2.0 * d3[i] * scale - scale) * amount;
            }
            line[x] = qRgba(channel(rgb[0]), channel(rgb[1]), channel(rgb[2]), channel(b.a));
        }
    }
    return out;
}

QImage normal(const core::UnityMaterial &material, const QHash<QString, QString> &assets)
{
    const Layer own = read(material.normalMap, assets);
    const Layer detail = material.hdrpDetail ? readOver(material, material.detailAlbedoMap, material.detailFollowsBase, assets)
                                             : readOver(material, material.detailNormalMap, false, assets);
    const bool redone = !own.isNull() && (own.import.fromGreyscale || own.import.flipGreen);
    if (detail.isNull() && !redone)
        return {};
    const Layer mask = detail.isNull() ? Layer() : read(material.detailMask, assets);
    const QSize size = sizeFor({&own, &detail});

    QImage out(size, QImage::Format_RGB32);
    for (int y = 0; y < size.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            const QPointF t = pointOf(x, y, size);
            Normal n = own.isNull() ? Normal{} : normalAt(own, t, material.normalStrength);
            if (!detail.isNull()) {
                // Whiteout blending, as Unity's BlendNormals, faded in by the mask.
                const Normal d = normalAt(detail, t, material.detailNormalScale, material.hdrpDetail);
                const Normal blended = Normal{n.x + d.x, n.y + d.y, n.z * d.z}.unit();
                const double amount = detailMask(material, mask, t);
                n = Normal{n.x + (blended.x - n.x) * amount, n.y + (blended.y - n.y) * amount, n.z + (blended.z - n.z) * amount}.unit();
            }
            line[x] = qRgb(channel(n.x * 0.5 + 0.5), channel(n.y * 0.5 + 0.5), channel(n.z * 0.5 + 0.5));
        }
    }
    return out;
}

} // namespace gitease::ui::SurfaceMap
