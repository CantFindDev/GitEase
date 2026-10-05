#pragma once

#include <QByteArray>
#include <QHash>
#include <QPointF>
#include <QString>

namespace gitease::core {

/// A colour as Unity writes it: red, green, blue and alpha from 0 to 1.
struct UnityColor {
    double r = 1.0;
    double g = 1.0;
    double b = 1.0;
    double a = 1.0;
    bool operator==(const UnityColor &) const = default;
};

/// One texture slot of a Unity material: the texture's asset id, and how it is tiled.
struct UnityTexture {
    QString guid;               ///< empty when the slot has no texture
    QPointF scale{1.0, 1.0};
    QPointF offset{0.0, 0.0};
};

/// What a Unity .mat file says about how a surface looks, read from its text (YAML). Built-in,
/// URP and HDRP names are all understood: _BaseColor or _Color, _BaseMap, _BaseColorMap or _MainTex,
/// and so on. Anything a shader adds beyond these is left out of the preview.
struct UnityMaterial {
    bool ok = false;            ///< the text read as a Unity material
    QString name;
    UnityColor baseColor;
    UnityTexture baseMap;
    UnityTexture normalMap;
    double normalStrength = 1.0;
    UnityColor emission{0.0, 0.0, 0.0, 1.0};
    UnityTexture emissionMap;
    double metallic = 0.0;
    double smoothness = 0.5;
    UnityTexture metallicMap;   ///< _MetallicGlossMap, or HDRP's _MaskMap
};

/// Reading Unity materials and finding their textures. The reading is pure; the search reads files.
class UnityMaterials {
public:
    /// Whether `path` is a Unity material file (".mat").
    static bool isMaterialPath(const QString &path);
    /// The material written in `text`; `ok` is false when it isn't one.
    static UnityMaterial parse(const QByteArray &text);
    /// The asset id ("guid: ...") a .meta file's text gives its asset, or empty.
    static QString guidOfMeta(const QByteArray &metaText);
    /// Every asset under `root` by the id its .meta gives it (absolute paths), skipping .git and
    /// Unity's own Library, Temp and Logs folders. Reads every .meta file: run it off the GUI thread.
    static QHash<QString, QString> assetsByGuid(const QString &root);
};

} // namespace gitease::core
