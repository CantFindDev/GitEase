#include "core/preview/UnityMaterial.h"
#include "core/preview/ShaderGraph.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMultiHash>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace gitease::core {
namespace {

/// "{r: 1, g: 0.5, b: 0, a: 1}" as a colour (components 0..1; HDR values are clamped).
UnityColor colorOf(const QString &value)
{
    static const QRegularExpression part(QStringLiteral(R"(([rgba])\s*:\s*(-?[0-9.eE+-]+))"));
    double rgba[4] = {1.0, 1.0, 1.0, 1.0};
    for (auto it = part.globalMatch(value); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        const int index = QStringLiteral("rgba").indexOf(match.captured(1));
        rgba[index] = std::clamp(match.captured(2).toDouble(), 0.0, 1.0);
    }
    return {rgba[0], rgba[1], rgba[2], rgba[3]};
}

/// "{x: 2, y: 2}" as a pair.
QPointF pairOf(const QString &value, QPointF fallback)
{
    static const QRegularExpression x(QStringLiteral(R"(x\s*:\s*(-?[0-9.eE+-]+))"));
    static const QRegularExpression y(QStringLiteral(R"(y\s*:\s*(-?[0-9.eE+-]+))"));
    const QRegularExpressionMatch mx = x.match(value);
    const QRegularExpressionMatch my = y.match(value);
    return {mx.hasMatch() ? mx.captured(1).toDouble() : fallback.x(), my.hasMatch() ? my.captured(1).toDouble() : fallback.y()};
}

/// The guid inside "{fileID: 2800000, guid: abc, type: 3}", or empty for "{fileID: 0}".
QString guidIn(const QString &value)
{
    static const QRegularExpression guid(QStringLiteral(R"(guid\s*:\s*([0-9a-fA-F]+))"));
    const QRegularExpressionMatch match = guid.match(value);
    return match.hasMatch() ? match.captured(1).toLower() : QString();
}

/// The first colour, texture or number named in `names` that the material or its shader has; the
/// colour's name, or empty for none.
QString colourOf(const UnityMaterial &material, const UnityShader &shader, const QStringList &names, UnityColor *out)
{
    for (const QString &name : names) {
        if (material.colors.contains(name) || shader.colors.contains(name)) {
            *out = material.colors.contains(name) ? material.colors.value(name) : shader.colors.value(name);
            return name;
        }
    }
    return {};
}

/// See colourOf; `chosen` gets the slot's name. A texture slot the material lists but leaves empty
/// takes no default: someone emptied it.
bool textureOf(const UnityMaterial &material, const UnityShader &shader, const QStringList &names, UnityTexture *out,
               QString *chosen = nullptr)
{
    for (const QString &name : names) {
        UnityTexture texture = material.textures.value(name);
        if (!material.textures.contains(name))
            texture.guid = shader.textures.value(name);
        if (!texture.guid.isEmpty()) {
            *out = texture;
            if (chosen)
                *chosen = name;
            return true;
        }
    }
    return false;
}

/// See colourOf.
bool numberOf(const UnityMaterial &material, const UnityShader &shader, const QStringList &names, double *out)
{
    for (const QString &name : names) {
        if (material.floats.contains(name) || shader.floats.contains(name)) {
            *out = material.floats.contains(name) ? material.floats.value(name) : shader.floats.value(name);
            return true;
        }
    }
    return false;
}

/// The number `name` from Unity's own Lit shaders (Built-in, URP, HDRP), or `fallback`. A shader in
/// the project counts it only when it declares it: a material keeps the numbers of every shader it
/// ever had, and a leftover "_Mode" from the Standard shader means nothing to a custom one.
double litNumber(const UnityMaterial &material, const UnityShader &shader, const char *name, double fallback)
{
    const QString key = QString::fromLatin1(name);
    if (shader.ok && !shader.floats.contains(key))
        return fallback;
    return material.floats.contains(key) ? material.floats.value(key) : shader.floats.value(key, fallback);
}

/// See litNumber, for a texture slot.
bool litTexture(const UnityMaterial &material, const UnityShader &shader, const char *name, UnityTexture *out)
{
    const QString key = QString::fromLatin1(name);
    if (shader.ok && !shader.textures.contains(key))
        return false;
    return textureOf(material, shader, {key}, out);
}

/// `names` as a list, for the standard names Unity's pipelines use.
QStringList namesOf(std::initializer_list<const char *> names)
{
    QStringList list;
    for (const char *name : names)
        list << QString::fromLatin1(name);
    return list;
}

/// The names in `names` that look like a surface's colour or picture, the likeliest first: for a
/// shader GitEase cannot read, "_TintColor" or "_AlbedoTex" is still better than plain white.
QStringList guessed(QStringList names)
{
    static const QRegularExpression likely(QStringLiteral("base|main|albedo|diffuse|tint|colou?r|tex"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression best(QStringLiteral("base|main|albedo|diffuse"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression other(QStringLiteral("emiss|spec|shadow|edge|outline|rim|fresnel|foam|fog|highlight|stroke|"
                                                         "blend|normal|bump|mask|noise|detail|height|parallax|occlusion|metal|"
                                                         "rough|smooth|gloss|light|brush|halftone|flow|dissolve|distort|ramp"),
                                          QRegularExpression::CaseInsensitiveOption);
    names.removeIf([](const QString &name) { return !likely.match(name).hasMatch() || other.match(name).hasMatch(); });
    std::sort(names.begin(), names.end());
    std::stable_partition(names.begin(), names.end(), [](const QString &name) { return best.match(name).hasMatch(); });
    return names;
}

/// Whether `name` is one of the names Unity's own Lit shaders give a surface's colour or picture.
bool isUsualName(const QString &name)
{
    static const QSet<QString> usual{QStringLiteral("_BaseColor"), QStringLiteral("_Color"), QStringLiteral("_BaseMap"),
                                     QStringLiteral("_BaseColorMap"), QStringLiteral("_MainTex")};
    return usual.contains(name);
}

/// Picks the material's colour, textures and numbers: the shader's own property names first, then
/// Unity's usual ones, then for colour and picture a guess from the names.
void choose(UnityMaterial &material, const UnityShader &shader)
{
    QStringList allColours = material.colors.keys() + shader.colors.keys();
    allColours.removeDuplicates();
    QStringList allTextures = material.textures.keys() + shader.textures.keys();
    allTextures.removeDuplicates();
    const auto one = [](const QString &name) { return name.isEmpty() ? QStringList() : QStringList{name}; };

    material.baseMap = {};
    if (!textureOf(material, shader, shader.baseMap + namesOf({"_BaseMap", "_BaseColorMap", "_MainTex"}), &material.baseMap))
        textureOf(material, shader, guessed(allTextures), &material.baseMap);
    material.baseColor = {};
    QString colour = colourOf(material, shader, shader.baseColor + namesOf({"_BaseColor", "_Color"}), &material.baseColor);
    if (colour.isEmpty())
        colour = colourOf(material, shader, guessed(allColours), &material.baseColor);
    // A shader's own colour over a texture is as often a blend or a shadow as a tint: the texture
    // alone is the safer picture. Unity's usual tint names, and a colour the shader marks, still tint.
    const bool marked = shader.markedColor && colour == shader.baseColor.value(0);
    if (!material.baseMap.guid.isEmpty() && !isUsualName(colour) && !marked)
        material.baseColor = {};
    // See-through or cut out: the shader's own settings, else the Lit shaders' (Built-in _Mode 1 is
    // Cutout and 2 and 3 Fade and Transparent; URP _Surface and _AlphaClip; HDRP _SurfaceType and
    // _AlphaCutoffEnable).
    const double mode = litNumber(material, shader, "_Mode", 0);
    material.transparent = shader.transparent || mode >= 2 || litNumber(material, shader, "_Surface", 0) == 1
                           || litNumber(material, shader, "_SurfaceType", 0) == 1;
    // The colour's alpha, and less again for glass that shows what is behind it.
    material.opacity = material.transparent ? std::clamp(material.baseColor.a * shader.opacity, 0.0, 1.0) : 1.0;
    material.cutout = !material.transparent
                      && (shader.cutout || mode == 1 || litNumber(material, shader, "_AlphaClip", 0) >= 0.5
                          || litNumber(material, shader, "_AlphaCutoffEnable", 0) >= 0.5);
    material.cutoff = std::clamp(litNumber(material, shader, "_Cutoff", litNumber(material, shader, "_AlphaCutoff", 0.5)), 0.0, 1.0);
    // URP's _Cull 0 is Both; HDRP says it with _DoubleSidedEnable.
    material.doubleSided = shader.doubleSided || litNumber(material, shader, "_Cull", 2) == 0
                           || litNumber(material, shader, "_DoubleSidedEnable", 0) >= 0.5;
    material.normalMap = {};
    textureOf(material, shader, one(shader.normalMap) + namesOf({"_BumpMap", "_NormalMap"}), &material.normalMap);
    material.normalStrength = 1.0;
    numberOf(material, shader, namesOf({"_BumpScale", "_NormalScale"}), &material.normalStrength);
    material.emission = {0.0, 0.0, 0.0, 1.0};
    const QString emission = colourOf(material, shader, one(shader.emission) + namesOf({"_EmissionColor", "_EmissiveColor"}), &material.emission);
    material.emissionMap = {};
    textureOf(material, shader, one(shader.emissionMap) + namesOf({"_EmissionMap", "_EmissiveColorMap"}), &material.emissionMap);
    // Built-in and URP Lit glow only with the _EMISSION keyword on; the colour stays in the file when it is off.
    if (!shader.ok && material.listsKeywords && emission == QLatin1StringView("_EmissionColor")
        && !material.keywords.contains(QLatin1StringView("_EMISSION"))) {
        material.emission = {0.0, 0.0, 0.0, 1.0};
        material.emissionMap = {};
    }
    material.metallic = 0.0;
    numberOf(material, shader, one(shader.metallic) + namesOf({"_Metallic"}), &material.metallic);
    material.metallic = std::clamp(material.metallic, 0.0, 1.0);
    material.smoothness = 0.5;
    numberOf(material, shader, one(shader.smoothness) + namesOf({"_Smoothness", "_Glossiness"}), &material.smoothness);
    material.smoothness = std::clamp(material.smoothness, 0.0, 1.0);

    // Metallic, smoothness and occlusion from textures. The Lit shaders read metallic from the map's
    // red and smoothness from its alpha (or the base map's alpha, "Albedo Alpha"), scaled by
    // _Smoothness in URP and _GlossMapScale in Built-in; HDRP's mask map remaps each between a low
    // and a high value and carries the occlusion in its green.
    material.metallicMap = {};
    QString mask;
    textureOf(material, shader, one(shader.metallicMap) + namesOf({"_MetallicGlossMap", "_MaskMap"}), &material.metallicMap, &mask);
    const bool hdrp = mask == QLatin1StringView("_MaskMap");
    const double scale = std::clamp(material.floats.contains(QStringLiteral("_Smoothness")) ? material.smoothness
                                                                                               : litNumber(material, shader, "_GlossMapScale", 1),
                                    0.0, 1.0);
    material.metallicRange = {0.0, 1.0};
    material.smoothnessRange = {0.0, scale};
    material.occlusionRange = {0.0, 1.0};
    material.maskOcclusion = false;
    material.maskSmoothness = false;
    if (!material.metallicMap.guid.isEmpty()) {
        if (shader.ok && !shader.metallicMap.isEmpty()) {
            // A graph's own map: smoothness from its alpha only when the graph wires it there too.
            material.maskSmoothness = shader.smoothnessMap == shader.metallicMap;
            material.smoothnessRange = {0.0, 1.0};
        } else if (hdrp) {
            material.maskSmoothness = true;
            material.maskOcclusion = true;
            material.metallicRange = {litNumber(material, shader, "_MetallicRemapMin", 0), litNumber(material, shader, "_MetallicRemapMax", 1)};
            material.smoothnessRange = {litNumber(material, shader, "_SmoothnessRemapMin", 0),
                                        litNumber(material, shader, "_SmoothnessRemapMax", 1)};
            material.occlusionRange = {litNumber(material, shader, "_AORemapMin", 0), litNumber(material, shader, "_AORemapMax", 1)};
        } else {
            material.maskSmoothness = true;
        }
    }
    material.smoothnessFromBaseAlpha = !hdrp && !material.baseMap.guid.isEmpty()
                                       && litNumber(material, shader, "_SmoothnessTextureChannel", 0) == 1;
    if (material.smoothnessFromBaseAlpha)
        material.maskSmoothness = false;
    material.occlusionMap = {};
    if (!material.maskOcclusion && litTexture(material, shader, "_OcclusionMap", &material.occlusionMap)) {
        const double strength = std::clamp(litNumber(material, shader, "_OcclusionStrength", 1), 0.0, 1.0);
        material.occlusionRange = {1.0 - strength, 1.0};
    }
    material.heightMap = {};
    material.height = 0.0;
    if (litTexture(material, shader, "_ParallaxMap", &material.heightMap))
        material.height = std::clamp(litNumber(material, shader, "_Parallax", 0.02), 0.0, 0.1);

    // The Specular workflow: Built-in's Standard (Specular setup) is shader 45 of Unity's own;
    // URP Lit says _WorkflowMode 0 and HDRP Lit _MaterialID 4. A Built-in material keeps the numbers
    // of a URP shader it once had, so those count only for a shader that isn't Unity's built-in one.
    const bool builtIn = material.shaderGuid == QLatin1StringView("0000000000000000f000000000000000");
    material.specular = shader.specular || (builtIn && material.shaderFileId == 45)
                        || (!builtIn && (litNumber(material, shader, "_WorkflowMode", 1) == 0
                                         || litNumber(material, shader, "_MaterialID", 1) == 4));
    material.specularColor = {0.2, 0.2, 0.2, 1.0};
    material.specularMap = {};
    material.specularSmoothness = false;
    if (material.specular) {
        material.metallic = 0.0;
        if (!hdrp) { // only HDRP's mask map still gives smoothness and occlusion
            material.metallicMap = {};
            material.maskSmoothness = false;
        }
        colourOf(material, shader, one(shader.specularColor) + namesOf({"_SpecColor", "_SpecularColor"}), &material.specularColor);
        QString map;
        textureOf(material, shader, one(shader.specularMap) + namesOf({"_SpecGlossMap", "_SpecularColorMap"}), &material.specularMap, &map);
        // Built-in and URP take the colour from the map alone and the smoothness from its alpha;
        // HDRP tints the map with the colour.
        if (map == QLatin1StringView("_SpecGlossMap")) {
            material.specularColor = {};
            material.specularSmoothness = !material.smoothnessFromBaseAlpha;
        }
    }

    // Detail maps, only on the first UV set (Built-in's _UVSec, HDRP's _UVDetail) and, for Unity's
    // own shaders, only with their keyword on.
    material.detailAlbedoMap = {};
    material.detailNormalMap = {};
    material.detailMask = {};
    material.hdrpDetail = false;
    material.detailFollowsBase = false;
    const bool detailKeyword = shader.ok || !material.listsKeywords
                               || std::any_of(material.keywords.cbegin(), material.keywords.cend(), [](const QString &keyword) {
                                      return keyword == QLatin1StringView("_DETAIL_MULX2") || keyword == QLatin1StringView("_DETAIL_SCALED")
                                             || keyword == QLatin1StringView("_DETAIL_MAP");
                                  });
    if (detailKeyword && litNumber(material, shader, "_UVSec", 0) == 0 && litNumber(material, shader, "_UVDetail", 0) == 0) {
        if (litTexture(material, shader, "_DetailMap", &material.detailAlbedoMap)) {
            material.hdrpDetail = true;
            material.detailFollowsBase = litNumber(material, shader, "_LinkDetailsWithBase", 1) >= 0.5;
            material.detailAlbedoScale = litNumber(material, shader, "_DetailAlbedoScale", 1);
            material.detailNormalScale = litNumber(material, shader, "_DetailNormalScale", 1);
            material.detailSmoothnessScale = litNumber(material, shader, "_DetailSmoothnessScale", 1);
            if (hdrp && !material.metallicMap.guid.isEmpty()) {
                material.detailMask = material.metallicMap;
                material.detailMaskChannel = 2;
            }
        } else {
            litTexture(material, shader, "_DetailAlbedoMap", &material.detailAlbedoMap);
            litTexture(material, shader, "_DetailNormalMap", &material.detailNormalMap);
            material.detailAlbedoScale = litNumber(material, shader, "_DetailAlbedoMapScale", 1);
            material.detailNormalScale = litNumber(material, shader, "_DetailNormalMapScale", 1);
            if (!material.detailAlbedoMap.guid.isEmpty() || !material.detailNormalMap.guid.isEmpty()) {
                litTexture(material, shader, "_DetailMask", &material.detailMask);
                material.detailMaskChannel = 3;
            }
        }
    }

    // A clear coat: URP Complex Lit turns it on with _ClearCoat, HDRP Lit just has a mask above 0.
    material.coat = 0.0;
    material.coatSmoothness = 1.0;
    material.coatMap = {};
    if (litNumber(material, shader, "_ClearCoat", 0) >= 0.5) {
        material.coat = std::clamp(litNumber(material, shader, "_ClearCoatMask", 0), 0.0, 1.0);
        material.coatSmoothness = std::clamp(litNumber(material, shader, "_ClearCoatSmoothness", 1), 0.0, 1.0);
        litTexture(material, shader, "_ClearCoatMap", &material.coatMap);
    } else if (const double coat = litNumber(material, shader, "_CoatMask", 0); coat > 0) {
        material.coat = std::clamp(coat, 0.0, 1.0);
        litTexture(material, shader, "_CoatMaskMap", &material.coatMap);
    }
}

/// What a Shader Graph draws with: its properties' defaults, and for each block of the surface the
/// properties wired into it, followed back at most `depth` nodes, the nearest first.
UnityShader fromGraph(const ShaderGraph &graph)
{
    UnityShader shader;
    if (!graph.ok || graph.subGraph)
        return shader;
    shader.ok = true;
    // A graph from before Shader Graph 10 keeps all of this on its master node instead of a target.
    const ShaderGraphNode *master = nullptr;
    if (graph.legacy) {
        master = graph.node(graph.masterNode);
        for (qsizetype i = 0; !master && i < graph.nodes.size(); ++i) {
            if (graph.nodes.at(i).type.endsWith(QLatin1StringView("MasterNode")))
                master = &graph.nodes.at(i);
        }
    }
    QList<ShaderGraphTarget> targets = graph.targets;
    if (master)
        targets.append({master->id, master->type, master->type, master->settings});
    for (const ShaderGraphTarget &target : std::as_const(targets)) {
        shader.unlit = shader.unlit || target.subTarget.contains(QLatin1StringView("Unlit"));
        for (const auto &[setting, value] : target.settings) {
            const bool on = value == QLatin1StringView("1") || value == QLatin1StringView("true");
            if (setting == QLatin1StringView("m_SurfaceType") && value == QLatin1StringView("1"))
                shader.transparent = true;
            // The older PBR master node says m_Model, also 0 for Specular.
            else if ((setting == QLatin1StringView("m_WorkflowMode") || setting == QLatin1StringView("m_Model"))
                     && value == QLatin1StringView("0"))
                shader.specular = true;
            // URP and Built-in say m_AlphaClip and m_RenderFace (0 is Both); HDRP m_AlphaTest and
            // m_DoubleSidedMode (anything but 0 draws both faces).
            else if ((setting == QLatin1StringView("m_AlphaClip") || setting == QLatin1StringView("m_AlphaTest")) && on)
                shader.cutout = true;
            else if ((setting == QLatin1StringView("m_RenderFace") && value == QLatin1StringView("0"))
                     || (setting == QLatin1StringView("m_DoubleSidedMode") && value != QLatin1StringView("0"))
                     || (setting == QLatin1StringView("m_TwoSided") && on))
                shader.doubleSided = true;
        }
    }
    // Glass: a see-through graph that draws what is behind it (Scene Color) looks clear in Unity.
    for (const ShaderGraphNode &node : graph.nodes) {
        if (shader.transparent && node.type == QLatin1StringView("SceneColorNode"))
            shader.opacity = 0.35;
    }
    for (const ShaderGraphInput &input : graph.inputs) {
        if (input.kind != QLatin1StringView("property") || input.reference.isEmpty())
            continue;
        if (input.type == ShaderValueType::Texture)
            shader.textures.insert(input.reference, input.textureGuid.toLower());
        else if (input.isColor && input.numbers.size() >= 3)
            shader.colors.insert(input.reference, {std::clamp(input.numbers[0], 0.0, 1.0), std::clamp(input.numbers[1], 0.0, 1.0),
                                                   std::clamp(input.numbers[2], 0.0, 1.0),
                                                   input.numbers.size() > 3 ? std::clamp(input.numbers[3], 0.0, 1.0) : 1.0});
        else if (input.type == ShaderValueType::Float && !input.numbers.isEmpty())
            shader.floats.insert(input.reference, input.numbers.first());
    }

    QHash<QString, QStringList> feeders; // node id -> the nodes wired into it, in the file's order
    for (const ShaderGraphEdge &edge : graph.edges)
        feeders[edge.toNode] << edge.fromNode;
    struct Found {
        QStringList colours;
        QStringList textures;
        QStringList numbers;
    };
    // The master node's ports for each block, their names without spaces: "Base Color" is HDRP's,
    // "Albedo" the PBR master's and "Color" the Unlit master's.
    static const QHash<QString, QStringList> masterPorts{
        {QStringLiteral(".BaseColor"), {QStringLiteral("BaseColor"), QStringLiteral("Albedo"), QStringLiteral("Color")}},
        {QStringLiteral(".NormalTS"), {QStringLiteral("Normal")}},
        {QStringLiteral(".Emission"), {QStringLiteral("Emission")}},
        {QStringLiteral(".Metallic"), {QStringLiteral("Metallic")}},
        {QStringLiteral(".Smoothness"), {QStringLiteral("Smoothness")}},
        {QStringLiteral(".Specular"), {QStringLiteral("Specular")}},
    };
    const auto wiredInto = [&](const char *block, int depth) {
        Found found;
        QString start;
        for (const QString &id : graph.fragment.blocks) {
            if (const ShaderGraphNode *node = graph.node(id); node && node->descriptor.endsWith(QLatin1StringView(block)))
                start = id;
        }
        QSet<QString> seen;
        QQueue<std::pair<QString, int>> queue;
        if (!start.isEmpty()) {
            seen.insert(start);
            queue.enqueue({start, 0});
        } else if (master) {
            // Only what is wired into the master node's port for this block.
            const QStringList names = masterPorts.value(QLatin1StringView(block));
            for (const ShaderGraphEdge &edge : graph.edges) {
                const ShaderGraphPort *port = edge.toNode == master->id ? master->port(edge.toPort) : nullptr;
                if (port && names.contains(QString(port->name).remove(QLatin1Char(' '))) && !seen.contains(edge.fromNode)) {
                    seen.insert(edge.fromNode);
                    queue.enqueue({edge.fromNode, 1});
                }
            }
        }
        while (!queue.isEmpty()) {
            const auto [id, distance] = queue.dequeue();
            const ShaderGraphNode *node = graph.node(id);
            if (!node)
                continue;
            if (node->type == QLatin1StringView("PropertyNode")) {
                if (const ShaderGraphInput *input = graph.input(node->input); input && !input->reference.isEmpty()) {
                    if (input->type == ShaderValueType::Texture)
                        found.textures << input->reference;
                    else if (input->isColor)
                        found.colours << input->reference;
                    else if (input->type == ShaderValueType::Float)
                        found.numbers << input->reference;
                }
                continue;
            }
            // A texture chosen on the sampling node itself rather than through a property.
            for (const ShaderGraphPort &port : node->ports) {
                if (!port.output && !port.textureGuid.isEmpty()) {
                    const QString name = QLatin1Char('#') + node->id;
                    shader.textures.insert(name, port.textureGuid.toLower());
                    found.textures << name;
                }
            }
            if (distance >= depth)
                continue;
            for (const QString &from : feeders.value(id)) {
                if (!seen.contains(from)) {
                    seen.insert(from);
                    queue.enqueue({from, distance + 1});
                }
            }
        }
        // Unity's usual names win wherever they are wired: a painterly graph that samples _BaseMap
        // and a brush texture is still coloured by _BaseMap.
        for (QStringList *list : {&found.colours, &found.textures})
            std::stable_partition(list->begin(), list->end(), isUsualName);
        return found;
    };
    const Found base = wiredInto(".BaseColor", 8);
    shader.baseColor = base.colours;
    shader.baseMap = base.textures;
    const Found normal = wiredInto(".NormalTS", 2);
    shader.normalMap = normal.textures.value(0);
    const Found emission = wiredInto(".Emission", 2);
    shader.emission = emission.colours.value(0);
    shader.emissionMap = emission.textures.value(0);
    shader.metallic = wiredInto(".Metallic", 1).numbers.value(0);
    shader.metallicMap = wiredInto(".Metallic", 3).textures.value(0);
    shader.smoothness = wiredInto(".Smoothness", 1).numbers.value(0);
    shader.smoothnessMap = wiredInto(".Smoothness", 3).textures.value(0);
    if (shader.specular) {
        shader.specularColor = wiredInto(".Specular", 1).colours.value(0);
        shader.specularMap = wiredInto(".Specular", 3).textures.value(0);
    }
    return shader;
}

/// What a hand-written .shader draws with, from its Properties block: "[MainColor]" and
/// "[MainTexture]" mark the surface's colour and picture, "[Normal]" a normal map.
UnityShader fromCode(const QString &code)
{
    UnityShader shader;
    static const QRegularExpression name(QStringLiteral(R"re(^\s*Shader\s*"([^"]*)")re"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch named = name.match(code);
    const qsizetype properties = code.indexOf(QLatin1StringView("Properties"));
    if (!named.hasMatch() || properties < 0)
        return shader;
    shader.ok = true;
    shader.unlit = named.captured(1).contains(QLatin1StringView("Unlit"), Qt::CaseInsensitive);
    const qsizetype open = code.indexOf(QLatin1Char('{'), properties);
    if (open < 0)
        return shader;
    qsizetype close = open;
    for (int level = 0; close < code.size(); ++close) {
        if (code[close] == QLatin1Char('{'))
            ++level;
        else if (code[close] == QLatin1Char('}') && --level == 0)
            break;
    }
    // [MainColor] _BaseColor ("Color", Color) = (1, 1, 1, 1)
    // _Glossiness ("Smoothness", Range(0.0, 1.0)) = 0.5
    static const QRegularExpression property(
        QStringLiteral(R"(^\s*((?:\[[^\]]*\]\s*)*)(\w+)\s*\(\s*"[^"]*"\s*,\s*(\w+)(?:\s*\([^)]*\))?\s*\)\s*=\s*(.*)$)"));
    static const QRegularExpression number(QStringLiteral(R"(-?[0-9]*\.?[0-9]+(?:[eE][-+]?[0-9]+)?)"));
    for (const QString &line : code.mid(open + 1, close - open - 1).split(QLatin1Char('\n'))) {
        const QRegularExpressionMatch match = property.match(line);
        if (!match.hasMatch())
            continue;
        const QString attributes = match.captured(1);
        const QString reference = match.captured(2);
        const QString type = match.captured(3);
        QList<double> numbers;
        for (auto it = number.globalMatch(match.captured(4)); it.hasNext();)
            numbers << it.next().captured(0).toDouble();
        if (type == QLatin1StringView("Color") && numbers.size() >= 3) {
            shader.colors.insert(reference, {std::clamp(numbers[0], 0.0, 1.0), std::clamp(numbers[1], 0.0, 1.0),
                                             std::clamp(numbers[2], 0.0, 1.0), numbers.size() > 3 ? std::clamp(numbers[3], 0.0, 1.0) : 1.0});
            if (attributes.contains(QLatin1StringView("MainColor"))) {
                shader.baseColor.prepend(reference);
                shader.markedColor = true;
            }
        } else if (type == QLatin1StringView("2D")) {
            shader.textures.insert(reference, {});
            if (attributes.contains(QLatin1StringView("MainTexture")))
                shader.baseMap.prepend(reference);
            else if (attributes.contains(QLatin1StringView("Normal")) && shader.normalMap.isEmpty())
                shader.normalMap = reference;
        } else if (!numbers.isEmpty()) {
            shader.floats.insert(reference, numbers.first());
        }
    }
    return shader;
}

} // namespace

bool UnityMaterials::isMaterialPath(const QString &path)
{
    return path.endsWith(QLatin1StringView(".mat"), Qt::CaseInsensitive);
}

UnityMaterial UnityMaterials::parse(const QByteArray &text)
{
    UnityMaterial material;
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    if (lines.isEmpty() || !text.contains("Material:"))
        return material;

    enum class Section { None, Textures, Floats, Colors, Keywords };
    Section section = Section::None;
    QString textureName; // the texture slot whose m_Texture / m_Scale / m_Offset lines follow
    QHash<QString, UnityTexture> textures;
    QHash<QString, double> floats;
    QHash<QString, UnityColor> colors;
    static const QRegularExpression entry(QStringLiteral(R"(^\s*-\s*([A-Za-z_]\w*)\s*:\s*(.*)$)"));
    static const QRegularExpression field(QStringLiteral(R"(^\s*(\w+)\s*:\s*(.*)$)"));

    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (section == Section::Keywords && !trimmed.startsWith(QLatin1StringView("- ")))
            section = Section::None;
        if (trimmed.startsWith(QLatin1StringView("m_Name:")) && material.name.isEmpty())
            material.name = trimmed.mid(7).trimmed();
        else if (trimmed.startsWith(QLatin1StringView("m_Shader:")) && material.shaderGuid.isEmpty()) {
            static const QRegularExpression fileId(QStringLiteral(R"(fileID\s*:\s*(-?[0-9]+))"));
            material.shaderGuid = guidIn(trimmed);
            material.shaderFileId = fileId.match(trimmed).captured(1).toLongLong();
        }
        else if (trimmed.startsWith(QLatin1StringView("m_ShaderKeywords:"))) {
            // Before Unity 2021.2: "m_ShaderKeywords: _EMISSION _NORMALMAP".
            material.listsKeywords = true;
            material.keywords << trimmed.mid(17).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        } else if (trimmed.startsWith(QLatin1StringView("m_ValidKeywords:"))) {
            // Since 2021.2 a list of its own, "[]" when empty.
            material.listsKeywords = true;
            section = Section::Keywords;
            continue;
        } else if (section == Section::Keywords && trimmed.startsWith(QLatin1StringView("- "))) {
            material.keywords << trimmed.mid(2).trimmed();
            continue;
        } else if (trimmed == QLatin1StringView("m_TexEnvs:"))
            section = Section::Textures;
        else if (trimmed == QLatin1StringView("m_Floats:"))
            section = Section::Floats;
        else if (trimmed == QLatin1StringView("m_Colors:"))
            section = Section::Colors;
        else if (trimmed.startsWith(QLatin1StringView("m_")) && !trimmed.startsWith(QLatin1StringView("m_Texture"))
                 && !trimmed.startsWith(QLatin1StringView("m_Scale")) && !trimmed.startsWith(QLatin1StringView("m_Offset"))
                 && trimmed.endsWith(QLatin1Char(':')))
            section = Section::None; // another list (m_Ints, m_BuildTextureStacks, ...)

        const QRegularExpressionMatch named = entry.match(line);
        if (named.hasMatch()) {
            const QString key = named.captured(1);
            const QString value = named.captured(2).trimmed();
            if (section == Section::Textures) {
                textureName = key;
                textures.insert(key, {});
            } else if (section == Section::Floats)
                floats.insert(key, value.toDouble());
            else if (section == Section::Colors)
                colors.insert(key, colorOf(value));
            continue;
        }
        if (section == Section::Textures && !textureName.isEmpty()) {
            const QRegularExpressionMatch part = field.match(line);
            if (!part.hasMatch())
                continue;
            UnityTexture &texture = textures[textureName];
            if (part.captured(1) == QLatin1StringView("m_Texture"))
                texture.guid = guidIn(part.captured(2));
            else if (part.captured(1) == QLatin1StringView("m_Scale"))
                texture.scale = pairOf(part.captured(2), {1.0, 1.0});
            else if (part.captured(1) == QLatin1StringView("m_Offset"))
                texture.offset = pairOf(part.captured(2), {0.0, 0.0});
        }
    }

    material.colors = colors;
    material.textures = textures;
    material.floats = floats;
    material.ok = true;
    choose(material, {});
    return material;
}

UnityShader UnityMaterials::parseShader(const QString &path, const QByteArray &text)
{
    if (path.endsWith(QLatin1StringView(".shadergraph"), Qt::CaseInsensitive))
        return fromGraph(ShaderGraphs::parse(text));
    return fromCode(QString::fromUtf8(text));
}

UnityMaterial UnityMaterials::withShader(const UnityMaterial &material, const UnityShader &shader)
{
    UnityMaterial drawn = material;
    if (!shader.ok)
        return drawn;
    drawn.unlit = shader.unlit;
    choose(drawn, shader);
    return drawn;
}

QHash<QString, QString> UnityMaterials::modelMaterials(const QByteArray &metaText)
{
    // externalObjects:
    //   - first:
    //       type: UnityEngine:Material
    //       assembly: UnityEngine.CoreModule
    //       name: M_Camel
    //     second: {fileID: 2100000, guid: 73efb28e145a42b4b840bafbba35005c, type: 2}
    QHash<QString, QString> materials;
    bool inside = false;
    QString type;
    QString name;
    for (QString line : QString::fromUtf8(metaText).split(QLatin1Char('\n'))) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        const qsizetype indent = line.indexOf(trimmed);
        if (trimmed == QLatin1StringView("externalObjects:")) {
            inside = true;
            continue;
        }
        if (!inside || trimmed.isEmpty())
            continue;
        if (indent <= 2 && !trimmed.startsWith(QLatin1Char('-'))) {
            inside = false; // the next field of the importer
            continue;
        }
        if (trimmed.startsWith(QLatin1StringView("- first:"))) {
            type.clear();
            name.clear();
        } else if (trimmed.startsWith(QLatin1StringView("type:"))) {
            type = trimmed.mid(5).trimmed();
        } else if (trimmed.startsWith(QLatin1StringView("name:"))) {
            name = trimmed.mid(5).trimmed();
        } else if (trimmed.startsWith(QLatin1StringView("second:")) && type == QLatin1StringView("UnityEngine:Material")) {
            if (const QString guid = guidIn(trimmed); !guid.isEmpty() && !name.isEmpty())
                materials.insert(name, guid);
        }
    }
    return materials;
}

UnityTextureImport UnityMaterials::textureImport(const QByteArray &metaText)
{
    // TextureImporter:
    //   ...
    //   convertToNormalMap: 1
    //   heightScale: 0.25
    //   textureType: 1
    //   flipGreenChannel: 1
    UnityTextureImport import;
    bool convert = false;
    static const QRegularExpression field(QStringLiteral(R"(^\s*(textureType|convertToNormalMap|heightScale|flipGreenChannel)\s*:\s*(\S+))"));
    for (const QByteArray &line : metaText.split('\n')) {
        const QRegularExpressionMatch match = field.match(QString::fromUtf8(line));
        if (!match.hasMatch())
            continue;
        const QString name = match.captured(1);
        const QString value = match.captured(2);
        if (name == QLatin1StringView("textureType"))
            import.normalMap = value == QLatin1StringView("1");
        else if (name == QLatin1StringView("convertToNormalMap"))
            convert = value == QLatin1StringView("1");
        else if (name == QLatin1StringView("heightScale"))
            import.bumpiness = std::clamp(value.toDouble(), 0.0, 1.0);
        else
            import.flipGreen = value == QLatin1StringView("1");
    }
    import.fromGreyscale = import.normalMap && convert;
    import.flipGreen = import.normalMap && import.flipGreen;
    return import;
}

QString UnityMaterials::guidOfMeta(const QByteArray &metaText)
{
    static const QRegularExpression guid(QStringLiteral(R"((?m)^guid\s*:\s*([0-9a-fA-F]+))"));
    const QRegularExpressionMatch match = guid.match(QString::fromUtf8(metaText.left(512)));
    return match.hasMatch() ? match.captured(1).toLower() : QString();
}

QHash<QString, QString> UnityMaterials::assetsByGuid(const QString &root)
{
    QHash<QString, QString> assets;
    static const QStringList skipped{QStringLiteral(".git"), QStringLiteral("Library"), QStringLiteral("Temp"), QStringLiteral("Logs"),
                                     QStringLiteral("obj")};
    const auto readMeta = [&assets](const QString &path) {
        QFile meta(path);
        if (!meta.open(QIODevice::ReadOnly))
            return;
        const QString guid = guidOfMeta(meta.read(512));
        if (!guid.isEmpty())
            assets.insert(guid, path.chopped(5)); // "x.png.meta" describes "x.png"
    };
    // The top level first, so Unity's own big folders are never walked at all.
    const QDir top(root);
    for (const QFileInfo &entry : top.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (entry.isFile()) {
            if (entry.fileName().endsWith(QLatin1StringView(".meta")))
                readMeta(entry.absoluteFilePath());
            continue;
        }
        if (skipped.contains(entry.fileName()))
            continue;
        QDirIterator it(entry.absoluteFilePath(), {QStringLiteral("*.meta")}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
            readMeta(it.next());
    }
    return assets;
}

UnityMaterial UnityMaterials::read(const QString &path, const QHash<QString, QString> &assets)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const UnityMaterial material = parse(file.readAll());
    return material.ok ? withShader(material, readShader(material.shaderGuid, assets)) : material;
}

UnityShader UnityMaterials::readShader(const QString &guid, const QHash<QString, QString> &assets)
{
    const QString path = assets.value(guid);
    if (path.isEmpty() || !(path.endsWith(QLatin1StringView(".shadergraph"), Qt::CaseInsensitive)
                            || path.endsWith(QLatin1StringView(".shader"), Qt::CaseInsensitive)))
        return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? parseShader(path, file.readAll()) : UnityShader{};
}

QHash<QString, UnityMaterial> UnityMaterials::forModel(const QString &model, const QStringList &names,
                                                        const QHash<QString, QString> &assets)
{
    QHash<QString, UnityMaterial> found;
    if (names.isEmpty())
        return found;
    QHash<QString, QString> assigned;
    if (QFile meta(model + QStringLiteral(".meta")); meta.open(QIODevice::ReadOnly))
        assigned = modelMaterials(meta.readAll());
    // Every .mat file by its name, for the names nothing assigns: Unity looks for one named after
    // the material (or "<model>-<material>"), nearest the model first.
    QMultiHash<QString, QString> byName;
    for (const QString &file : assets) {
        if (isMaterialPath(file))
            byName.insert(QFileInfo(file).completeBaseName().toLower(), file);
    }
    const QString folder = QFileInfo(model).absolutePath() + QLatin1Char('/');
    const QString modelName = QFileInfo(model).completeBaseName().toLower();
    const auto nearness = [&folder](const QString &file) {
        qsizetype shared = 0;
        while (shared < file.size() && shared < folder.size() && file[shared] == folder[shared])
            ++shared;
        return shared;
    };
    for (const QString &name : names) {
        QString file = assets.value(assigned.value(name));
        if (file.isEmpty()) {
            QStringList candidates = byName.values(name.toLower()) + byName.values(modelName + QLatin1Char('-') + name.toLower());
            std::sort(candidates.begin(), candidates.end());
            std::stable_sort(candidates.begin(), candidates.end(),
                             [&nearness](const QString &a, const QString &b) { return nearness(a) > nearness(b); });
            file = candidates.value(0);
        }
        if (file.isEmpty())
            continue;
        if (const UnityMaterial material = read(file, assets); material.ok)
            found.insert(name, material);
    }
    return found;
}

} // namespace gitease::core
