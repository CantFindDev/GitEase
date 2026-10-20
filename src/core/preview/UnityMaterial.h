#pragma once

#include <QByteArray>
#include <QHash>
#include <QPointF>
#include <QString>
#include <QStringList>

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

/// Which of a shader's properties make up the parts of a surface GitEase draws, and the defaults a
/// material that never changed a property gets. Read from a Shader Graph (by following the wires
/// back from its Base Color, Emission, ... blocks) or from a hand-written .shader file's Properties.
/// A part's name is empty when the shader gives none.
struct UnityShader {
    bool ok = false;            ///< the text read as a shader
    bool unlit = false;         ///< it draws without light
    bool transparent = false;   ///< it is drawn see-through, by its alpha
    double opacity = 1.0;       ///< how much of the alpha shows: less for glass that draws what is behind it
    QStringList baseColor;      ///< the colours that feed the surface's colour, the likeliest first
    bool markedColor = false;   ///< the first of them is marked as the surface's colour ([MainColor])
    QStringList baseMap;        ///< the textures that do
    QString normalMap;
    QString emission;
    QString emissionMap;
    QString metallic;
    QString smoothness;
    QString metallicMap;
    QString smoothnessMap;      ///< the texture wired into Smoothness: the metallic map's alpha when it is the same one
    bool specular = false;      ///< the Specular workflow: a specular colour in place of metallic
    QString specularColor;      ///< the colour wired into Specular
    QString specularMap;        ///< the texture wired into Specular
    bool cutout = false;       ///< pixels under the alpha clip threshold are left out
    bool doubleSided = false;   ///< both faces are drawn
    QHash<QString, UnityColor> colors;   ///< every colour's default, by property name
    QHash<QString, QString> textures;    ///< every texture's default asset id; empty for none
    QHash<QString, double> floats;       ///< every number's default
};

/// What a Unity .mat file says about how a surface looks, read from its text (YAML). Built-in,
/// URP and HDRP names are all understood: _BaseColor or _Color, _BaseMap, _BaseColorMap or _MainTex,
/// and so on. A custom shader's own names come from the shader (UnityMaterials::withShader); without
/// it, a colour and a texture are guessed from their names ("_TintColor", "_AlbedoTex").
struct UnityMaterial {
    bool ok = false;            ///< the text read as a Unity material
    QString name;
    QString shaderGuid;         ///< the shader's asset id; empty or all zeros for Unity's built-in ones
    qint64 shaderFileId = 0;    ///< which of Unity's built-in shaders: 45 is Standard (Specular setup)
    bool unlit = false;       ///< its shader draws without light
    double opacity = 1.0;       ///< 1 opaque; less for a see-through shader
    UnityColor baseColor;
    UnityTexture baseMap;
    UnityTexture normalMap;
    double normalStrength = 1.0;
    UnityColor emission{0.0, 0.0, 0.0, 1.0};
    UnityTexture emissionMap;
    double metallic = 0.0;
    double smoothness = 0.5;
    /// _MetallicGlossMap (metallic in red, smoothness in alpha), or HDRP's _MaskMap (occlusion in
    /// green as well). Where a map is read, its value v becomes low + (high - low) * v of each range.
    UnityTexture metallicMap;
    bool maskSmoothness = false;          ///< the metallic map's alpha is the smoothness
    bool maskOcclusion = false;           ///< the metallic map's green is the occlusion (HDRP)
    bool smoothnessFromBaseAlpha = false; ///< the base map's alpha is the smoothness ("Albedo Alpha")
    QPointF metallicRange{0.0, 1.0};
    QPointF smoothnessRange{0.0, 1.0};
    QPointF occlusionRange{0.0, 1.0};
    UnityTexture occlusionMap;            ///< _OcclusionMap, read from its green
    UnityTexture heightMap;               ///< _ParallaxMap, read from its green
    double height = 0.0;                  ///< how deep the height map looks (_Parallax)
    /// The Specular workflow (Built-in "Standard (Specular setup)", URP Lit's _WorkflowMode 0, HDRP
    /// Lit's Specular Color type): the surface's shine has a colour of its own instead of metallic.
    bool specular = false;
    UnityColor specularColor{0.2, 0.2, 0.2, 1.0};
    UnityTexture specularMap;             ///< _SpecGlossMap (smoothness in alpha) or HDRP's _SpecularColorMap
    bool specularSmoothness = false;      ///< the specular map's alpha is the smoothness
    /// Detail maps, laid over the surface at their own tiling where the detail mask lets them:
    /// Built-in and URP's _DetailAlbedoMap and _DetailNormalMap, or HDRP's one _DetailMap (grey
    /// albedo in red, the normal's y in green, smoothness in blue, its x in alpha).
    UnityTexture detailAlbedoMap;
    UnityTexture detailNormalMap;
    bool hdrpDetail = false;              ///< detailAlbedoMap is HDRP's _DetailMap, which holds all three
    bool detailFollowsBase = false;       ///< the detail tiling applies on top of the base map's (HDRP)
    double detailAlbedoScale = 1.0;
    double detailNormalScale = 1.0;
    double detailSmoothnessScale = 1.0;
    UnityTexture detailMask;              ///< where the details show; everywhere when empty
    int detailMaskChannel = 3;            ///< 0 red .. 3 alpha: _DetailMask's alpha, HDRP's mask map blue
    /// A clear coat over the surface: URP Complex Lit's _ClearCoatMask, HDRP's _CoatMask; the map's red
    /// scales it.
    double coat = 0.0;
    double coatSmoothness = 1.0;
    UnityTexture coatMap;
    bool transparent = false;            ///< drawn see-through by its alpha
    bool cutout = false;                  ///< pixels whose alpha is under `cutoff` are left out
    double cutoff = 0.5;
    bool doubleSided = false;             ///< both faces are drawn
    QStringList keywords;                 ///< the shader keywords turned on (_EMISSION, ...)
    bool listsKeywords = false;           ///< the file says which keywords are on (keywords may be empty)
    QHash<QString, UnityColor> colors;     ///< every colour the file lists, by property name
    QHash<QString, UnityTexture> textures; ///< every texture slot, set or not
    QHash<QString, double> floats;         ///< every number
};

/// How a texture's .meta says Unity imports it, where that changes how it is drawn.
struct UnityTextureImport {
    bool normalMap = false;     ///< imported as a normal map (textureType 1)
    bool fromGreyscale = false; ///< a greyscale height picture Unity turns into a normal map
    double bumpiness = 0.25;    ///< how strong that normal map is (heightScale)
    bool flipGreen = false;     ///< the normal map's green is turned over (DirectX style)
};

/// Reading Unity materials and finding their textures. The reading is pure; the search reads files.
class UnityMaterials {
public:
    /// Whether `path` is a Unity material file (".mat").
    static bool isMaterialPath(const QString &path);
    /// The material written in `text`; `ok` is false when it isn't one.
    static UnityMaterial parse(const QByteArray &text);
    /// The shader written in `text`, a Shader Graph when `path` ends in ".shadergraph", else a
    /// .shader file's code; `ok` is false when it reads as neither.
    static UnityShader parseShader(const QString &path, const QByteArray &text);
    /// `material` drawn the way `shader` draws it: the shader's own property names pick the colour,
    /// textures and numbers, a property the file doesn't list takes the shader's default, and
    /// Unity's usual names fill in what the shader doesn't say.
    static UnityMaterial withShader(const UnityMaterial &material, const UnityShader &shader);
    /// The materials a model's .meta text assigns by hand ("externalObjects"): asset id by the
    /// material's name in the model file.
    static QHash<QString, QString> modelMaterials(const QByteArray &metaText);
    /// How the texture .meta text `metaText` imports its picture.
    static UnityTextureImport textureImport(const QByteArray &metaText);
    /// The asset id ("guid: ...") a .meta file's text gives its asset, or empty.
    static QString guidOfMeta(const QByteArray &metaText);
    /// Every asset under `root` by the id its .meta gives it (absolute paths), skipping .git and
    /// Unity's own Library, Temp and Logs folders. Reads every .meta file: run it off the GUI thread.
    static QHash<QString, QString> assetsByGuid(const QString &root);
    /// The shader with the asset id `guid`, read from its file found through `assets`; `ok` is false
    /// for one that isn't in the project (Unity's own) or isn't a shader. Reads a file.
    static UnityShader readShader(const QString &guid, const QHash<QString, QString> &assets);
    /// The material in the .mat file `path` drawn the way its shader draws it, the shader found
    /// through `assets` (Unity's built-in ones are not in the project and are read by their names).
    /// Reads files.
    static UnityMaterial read(const QString &path, const QHash<QString, QString> &assets);
    /// For each of `names`, the material in the model file `model` (the copy in the project) the
    /// way Unity picks it: assigned in the model's .meta, else a .mat file of that name, the one
    /// nearest the model first. A name with neither is left out. Reads files: run it off the GUI thread.
    static QHash<QString, UnityMaterial> forModel(const QString &model, const QStringList &names,
                                                  const QHash<QString, QString> &assets);
};

} // namespace gitease::core
