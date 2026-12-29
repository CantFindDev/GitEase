#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "core/model/FileDiff.h"
#include "core/preview/UnityMaterial.h"
#include "core/resources/ResourcePaths.h"
#include "ui/preview/SurfaceMap.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/ImageCompareView.h"
#include "ui/widgets/ModelCompareView.h"
#include "ui/widgets/ModelLoader.h"
#include "ui/widgets/ModelMeasure.h"
#include "ui/widgets/TextDiffView.h"
#include "ui/components/Inputs.h"

#if defined(_MSC_VER)
#include <crtdbg.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#endif
#include <QElapsedTimer>
#include <bit>
#include <cmath>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>
#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dskin_p.h>
#include <QQuickItem>
#include <QQuickWidget>
#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QtEndian>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QToolButton>

using namespace gitease;

// The Content Viewer: a Markdown file offered rendered rather than as a list of changed lines, and
// two pictures compared side by side, one sliding over the other, or one faded through the other
// (docs/07).
class TestPreview : public QObject
{
    Q_OBJECT

private slots:
    void aModelThatCannotBeReadMeasuresAsNothing()
    {
        QTemporaryDir dir;
        for (const QString &name : {QStringLiteral("broken.fbx"), QStringLiteral("empty.fbx"), QStringLiteral("missing.fbx")}) {
            const QString path = dir.filePath(name);
            if (name != QLatin1StringView("missing.fbx")) {
                QFile file(path);
                QVERIFY(file.open(QIODevice::WriteOnly));
                if (name == QLatin1StringView("broken.fbx"))
                    file.write("Kaydara FBX Binary  \x00\x1a\x00 and then nothing a model has");
            }
            QVERIFY(!ui::measureModel(path).ok);
        }
    }

    void readsAUnityMaterial()
    {
        const QByteArray mat = R"(%YAML 1.1
--- !u!21 &2100000
Material:
  m_Name: T_Camel_Metal
  m_Shader: {fileID: 4800000, guid: 933532a4fcc9baf4fa0491de14d08ed7, type: 3}
  m_SavedProperties:
    serializedVersion: 3
    m_TexEnvs:
    - _BaseMap:
        m_Texture: {fileID: 2800000, guid: 3A1b2c3d4e5f60718293a4b5c6d7e8f9, type: 3}
        m_Scale: {x: 2, y: 3}
        m_Offset: {x: 0, y: 0.5}
    - _BumpMap:
        m_Texture: {fileID: 0}
        m_Scale: {x: 1, y: 1}
        m_Offset: {x: 0, y: 0}
    m_Ints: []
    m_Floats:
    - _BumpScale: 1
    - _Metallic: 0.8
    - _Smoothness: 0.25
    m_Colors:
    - _BaseColor: {r: 1, g: 0.5, b: 0.25, a: 1}
    - _EmissionColor: {r: 0, g: 0, b: 0, a: 1}
)";
        const core::UnityMaterial material = core::UnityMaterials::parse(mat);
        QVERIFY(material.ok);
        QCOMPARE(material.name, QStringLiteral("T_Camel_Metal"));
        QCOMPARE(material.baseMap.guid, QStringLiteral("3a1b2c3d4e5f60718293a4b5c6d7e8f9"));
        QCOMPARE(material.baseMap.scale, QPointF(2, 3));
        QCOMPARE(material.baseMap.offset, QPointF(0, 0.5));
        QVERIFY(material.normalMap.guid.isEmpty());
        QCOMPARE(material.metallic, 0.8);
        QCOMPARE(material.smoothness, 0.25);
        QCOMPARE(material.baseColor, (core::UnityColor{1, 0.5, 0.25, 1}));
        QVERIFY(core::UnityMaterials::isMaterialPath(QStringLiteral("Assets/Camel.MAT")));
        QVERIFY(!core::UnityMaterials::parse("just text").ok);
        QCOMPARE(core::UnityMaterials::guidOfMeta("fileFormatVersion: 2\nguid: ABCdef0123\nTextureImporter:\n"), QStringLiteral("abcdef0123"));
    }

    void materialsFollowTheirShader()
    {
        // A custom shader's own names: the material keeps "_GlassColor", which nothing in Unity's
        // usual list names; the shader marks it [MainColor] and its picture [MainTexture].
        const QByteArray mat = "%YAML 1.1\n--- !u!21 &2100000\nMaterial:\n  m_Name: Glass\n"
                               "  m_Shader: {fileID: 4800000, guid: aaaa, type: 3}\n  m_SavedProperties:\n"
                               "    m_TexEnvs:\n    - _Pattern:\n        m_Texture: {fileID: 2800000, guid: bbbb, type: 3}\n"
                               "        m_Scale: {x: 1, y: 1}\n        m_Offset: {x: 0, y: 0}\n"
                               "    m_Floats:\n    - _Shine: 0.2\n"
                               "    m_Colors:\n    - _BaseColor: {r: 1, g: 1, b: 1, a: 1}\n"
                               "    - _GlassColor: {r: 0.25, g: 0.5, b: 1, a: 1}\n";
        const core::UnityMaterial material = core::UnityMaterials::parse(mat);
        QCOMPARE(material.shaderGuid, QStringLiteral("aaaa"));
        QCOMPARE(material.baseColor, (core::UnityColor{1, 1, 1, 1})); // a leftover _BaseColor, without the shader
        const core::UnityShader shader = core::UnityMaterials::parseShader(
            QStringLiteral("Glass.shader"),
            "Shader \"Custom/Glass Unlit\"\n{\n  Properties\n  {\n"
            "    [MainColor] _GlassColor (\"Glass\", Color) = (1, 1, 1, 1)\n"
            "    [MainTexture] _Pattern (\"Pattern\", 2D) = \"white\" {}\n"
            "    [Normal] _Bumps (\"Bumps\", 2D) = \"bump\" {}\n"
            "    _Shine (\"Shine\", Range(0, 1)) = 0.5\n  }\n  SubShader { Pass { } }\n}\n");
        QVERIFY(shader.ok);
        QVERIFY(shader.unlit);
        QCOMPARE(shader.baseColor, QStringList{QStringLiteral("_GlassColor")});
        QCOMPARE(shader.baseMap, QStringList{QStringLiteral("_Pattern")});
        QCOMPARE(shader.normalMap, QStringLiteral("_Bumps"));
        QCOMPARE(shader.floats.value(QStringLiteral("_Shine")), 0.5);
        const core::UnityMaterial drawn = core::UnityMaterials::withShader(material, shader);
        QVERIFY(drawn.unlit);
        QCOMPARE(drawn.baseColor, (core::UnityColor{0.25, 0.5, 1, 1}));
        QCOMPARE(drawn.baseMap.guid, QStringLiteral("bbbb"));

        // No shader in the project: a colour and a picture are guessed from their names, and a
        // shadow colour is never taken for the surface's.
        const core::UnityMaterial guessed = core::UnityMaterials::parse(
            "Material:\n  m_SavedProperties:\n    m_TexEnvs:\n    - _NoiseTex:\n        m_Texture: {fileID: 2800000, guid: cccc, type: 3}\n"
            "    - _AlbedoTex:\n        m_Texture: {fileID: 2800000, guid: dddd, type: 3}\n"
            "    m_Colors:\n    - _ShadowColor: {r: 0, g: 0, b: 0, a: 1}\n    - _TintColor: {r: 0, g: 1, b: 0, a: 1}\n");
        QCOMPARE(guessed.baseMap.guid, QStringLiteral("dddd"));
        // A custom colour over a texture is left off: it is as often a blend or a shadow as a tint.
        QCOMPARE(guessed.baseColor, (core::UnityColor{1, 1, 1, 1}));
        const core::UnityMaterial plain = core::UnityMaterials::parse(
            "Material:\n  m_SavedProperties:\n    m_Colors:\n    - _ShadowColor: {r: 0, g: 0, b: 0, a: 1}\n"
            "    - Color_1B2A4228: {r: 0, g: 1, b: 0, a: 1}\n");
        QCOMPARE(plain.baseColor, (core::UnityColor{0, 1, 0, 1}));

        // The materials a model's .meta assigns by hand, by their name in the model file.
        const QHash<QString, QString> assigned = core::UnityMaterials::modelMaterials(
            "ModelImporter:\n  externalObjects:\n  - first:\n      type: UnityEngine:Material\n      assembly: UnityEngine.CoreModule\n"
            "      name: M_Camel\n    second: {fileID: 2100000, guid: ABCD, type: 2}\n  - first:\n      type: UnityEngine:Mesh\n"
            "      name: SM_Camel\n    second: {fileID: 0, guid: ffff, type: 2}\n  materials:\n    materialImportMode: 2\n");
        QCOMPARE(assigned, (QHash<QString, QString>{{QStringLiteral("M_Camel"), QStringLiteral("abcd")}}));
    }

    void unityMaterialsKeepTheirMapsAndModes()
    {
        // URP Lit: a metallic map with smoothness in its alpha scaled by _Smoothness, an occlusion map,
        // cut out, both faces, and an emission colour that stays dark while _EMISSION is off.
        const QByteArray urp = "Material:\n  m_Name: Leaves\n  m_ValidKeywords:\n  - _ALPHATEST_ON\n  - _NORMALMAP\n"
                               "  m_InvalidKeywords: []\n  m_SavedProperties:\n    m_TexEnvs:\n"
                               "    - _BaseMap:\n        m_Texture: {fileID: 2800000, guid: aaaa, type: 3}\n"
                               "    - _MetallicGlossMap:\n        m_Texture: {fileID: 2800000, guid: bbbb, type: 3}\n"
                               "    - _OcclusionMap:\n        m_Texture: {fileID: 2800000, guid: cccc, type: 3}\n"
                               "    m_Floats:\n    - _AlphaClip: 1\n    - _Cull: 0\n    - _Cutoff: 0.3\n"
                               "    - _OcclusionStrength: 0.5\n    - _Smoothness: 0.8\n    - _Surface: 0\n"
                               "    m_Colors:\n    - _EmissionColor: {r: 1, g: 0, b: 0, a: 1}\n";
        const core::UnityMaterial leaves = core::UnityMaterials::parse(urp);
        QVERIFY(leaves.listsKeywords);
        QCOMPARE(leaves.keywords, (QStringList{QStringLiteral("_ALPHATEST_ON"), QStringLiteral("_NORMALMAP")}));
        QVERIFY(leaves.cutout);
        QVERIFY(!leaves.transparent);
        QCOMPARE(leaves.cutoff, 0.3);
        QVERIFY(leaves.doubleSided);
        QCOMPARE(leaves.emission, (core::UnityColor{0, 0, 0, 1}));
        QCOMPARE(leaves.metallicMap.guid, QStringLiteral("bbbb"));
        QVERIFY(leaves.maskSmoothness);
        QVERIFY(!leaves.maskOcclusion);
        QCOMPARE(leaves.smoothnessRange, QPointF(0, 0.8));
        QCOMPARE(leaves.occlusionMap.guid, QStringLiteral("cccc"));
        QCOMPARE(leaves.occlusionRange, QPointF(0.5, 1));
        QVERIFY(ui::SurfaceMap::needed(leaves));

        // HDRP: the mask map carries occlusion too, each part remapped; Built-in's Fade is see-through.
        const core::UnityMaterial hdrp = core::UnityMaterials::parse(
            "Material:\n  m_SavedProperties:\n    m_TexEnvs:\n    - _MaskMap:\n        m_Texture: {fileID: 2800000, guid: dddd, type: 3}\n"
            "    m_Floats:\n    - _DoubleSidedEnable: 1\n    - _SmoothnessRemapMax: 0.6\n    - _AORemapMin: 0.2\n");
        QVERIFY(hdrp.maskSmoothness && hdrp.maskOcclusion);
        QCOMPARE(hdrp.smoothnessRange, QPointF(0, 0.6));
        QCOMPARE(hdrp.occlusionRange, QPointF(0.2, 1));
        QVERIFY(hdrp.doubleSided);
        const core::UnityMaterial fade = core::UnityMaterials::parse(
            "Material:\n  m_ShaderKeywords: _EMISSION\n  m_SavedProperties:\n    m_Floats:\n    - _Mode: 2\n"
            "    m_Colors:\n    - _Color: {r: 1, g: 1, b: 1, a: 0.5}\n    - _EmissionColor: {r: 0, g: 1, b: 0, a: 1}\n");
        QVERIFY(fade.transparent);
        QCOMPARE(fade.opacity, 0.5);
        QCOMPARE(fade.emission, (core::UnityColor{0, 1, 0, 1}));
        QVERIFY(!ui::SurfaceMap::needed(fade));

        // The made picture: metallic from red, roughness from alpha within the range, occlusion
        // from the occlusion map's green within its range.
        QTemporaryDir dir;
        QImage mask(4, 4, QImage::Format_ARGB32);
        mask.fill(qRgba(255, 0, 0, 255));
        QImage occlusion(4, 4, QImage::Format_ARGB32);
        occlusion.fill(qRgba(0, 0, 0, 255));
        QVERIFY(mask.save(dir.filePath(QStringLiteral("mask.png"))));
        QVERIFY(occlusion.save(dir.filePath(QStringLiteral("ao.png"))));
        const QHash<QString, QString> assets{{QStringLiteral("bbbb"), dir.filePath(QStringLiteral("mask.png"))},
                                             {QStringLiteral("cccc"), dir.filePath(QStringLiteral("ao.png"))}};
        const QImage made = ui::SurfaceMap::make(leaves, assets);
        QCOMPARE(made.size(), QSize(4, 4));
        const QRgb pixel = made.pixel(1, 1);
        QCOMPARE(qRed(pixel), 255);
        QCOMPARE(qGreen(pixel), 51);  // 1 - 0.8
        QCOMPARE(qBlue(pixel), 128);  // 0.5 + 0.5 * 0
        QVERIFY(ui::SurfaceMap::make(leaves, {}).isNull());
    }

    void unityMaterialsKeepSpecularDetailAndCoat()
    {
        // Built-in Standard (Specular setup), shader 45 of Unity's own: the colour comes from the map
        // alone, smoothness from its alpha scaled by _GlossMapScale; a leftover metallic map is unused.
        const core::UnityMaterial builtIn = core::UnityMaterials::parse(
            "Material:\n  m_Shader: {fileID: 45, guid: 0000000000000000f000000000000000, type: 0}\n"
            "  m_ShaderKeywords: _DETAIL_MULX2 _SPECGLOSSMAP\n  m_SavedProperties:\n    m_TexEnvs:\n"
            "    - _DetailAlbedoMap:\n        m_Texture: {fileID: 2800000, guid: d1, type: 3}\n        m_Scale: {x: 4, y: 4}\n"
            "        m_Offset: {x: 0, y: 0}\n"
            "    - _DetailMask:\n        m_Texture: {fileID: 2800000, guid: d2, type: 3}\n"
            "    - _DetailNormalMap:\n        m_Texture: {fileID: 2800000, guid: d3, type: 3}\n"
            "    - _MetallicGlossMap:\n        m_Texture: {fileID: 2800000, guid: 01d0, type: 3}\n"
            "    - _SpecGlossMap:\n        m_Texture: {fileID: 2800000, guid: 5151, type: 3}\n"
            "    m_Floats:\n    - _DetailNormalMapScale: 0.5\n    - _GlossMapScale: 0.7\n    - _WorkflowMode: 1\n"
            "    m_Colors:\n    - _SpecColor: {r: 1, g: 0, b: 0, a: 1}\n");
        QCOMPARE(builtIn.shaderFileId, qint64(45));
        QVERIFY(builtIn.specular);
        QCOMPARE(builtIn.specularMap.guid, QStringLiteral("5151"));
        QCOMPARE(builtIn.specularColor, (core::UnityColor{1, 1, 1, 1}));
        QVERIFY(builtIn.specularSmoothness);
        QCOMPARE(builtIn.smoothnessRange, QPointF(0, 0.7));
        QVERIFY(builtIn.metallicMap.guid.isEmpty());
        QCOMPARE(builtIn.detailAlbedoMap.guid, QStringLiteral("d1"));
        QCOMPARE(builtIn.detailAlbedoMap.scale, QPointF(4, 4));
        QCOMPARE(builtIn.detailNormalMap.guid, QStringLiteral("d3"));
        QCOMPARE(builtIn.detailNormalScale, 0.5);
        QCOMPARE(builtIn.detailMask.guid, QStringLiteral("d2"));
        QCOMPARE(builtIn.detailMaskChannel, 3);
        QVERIFY(!builtIn.hdrpDetail);

        // URP Lit says Specular with _WorkflowMode 0 and keeps _SpecColor without a map; without its
        // detail keyword the detail map is not drawn. Complex Lit's clear coat.
        const core::UnityMaterial urp = core::UnityMaterials::parse(
            "Material:\n  m_Shader: {fileID: 4800000, guid: 933532a4fcc9baf4fa0491de14d08ed7, type: 3}\n"
            "  m_ValidKeywords:\n  - _SPECULAR_SETUP\n  m_SavedProperties:\n    m_TexEnvs:\n"
            "    - _DetailAlbedoMap:\n        m_Texture: {fileID: 2800000, guid: d1, type: 3}\n"
            "    m_Floats:\n    - _ClearCoat: 1\n    - _ClearCoatMask: 0.6\n    - _ClearCoatSmoothness: 0.9\n"
            "    - _WorkflowMode: 0\n    m_Colors:\n    - _SpecColor: {r: 0.5, g: 0.5, b: 0, a: 1}\n");
        QVERIFY(urp.specular);
        QCOMPARE(urp.specularColor, (core::UnityColor{0.5, 0.5, 0, 1}));
        QVERIFY(urp.detailAlbedoMap.guid.isEmpty());
        QCOMPARE(urp.coat, 0.6);
        QCOMPARE(urp.coatSmoothness, 0.9);

        // HDRP: one detail map, masked by the mask map's blue, its tiling on top of the base map's.
        const core::UnityMaterial hdrp = core::UnityMaterials::parse(
            "Material:\n  m_ValidKeywords:\n  - _DETAIL_MAP\n  - _MASKMAP\n  m_SavedProperties:\n    m_TexEnvs:\n"
            "    - _DetailMap:\n        m_Texture: {fileID: 2800000, guid: d0d0, type: 3}\n"
            "    - _MaskMap:\n        m_Texture: {fileID: 2800000, guid: eeee, type: 3}\n"
            "    m_Floats:\n    - _CoatMask: 0.3\n    - _DetailSmoothnessScale: 0.4\n    - _MaterialID: 1\n");
        QVERIFY(!hdrp.specular);
        QVERIFY(hdrp.hdrpDetail);
        QVERIFY(hdrp.detailFollowsBase);
        QCOMPARE(hdrp.detailMask.guid, QStringLiteral("eeee"));
        QCOMPARE(hdrp.detailMaskChannel, 2);
        QCOMPARE(hdrp.detailSmoothnessScale, 0.4);
        QCOMPARE(hdrp.coat, 0.3);

        // A texture's .meta: a greyscale picture made into a normal map, and green turned over.
        const core::UnityTextureImport bump = core::UnityMaterials::textureImport(
            "TextureImporter:\n  mipmaps:\n    mipMapMode: 0\n  bumpmap:\n    convertToNormalMap: 1\n    heightScale: 0.1\n"
            "  textureType: 1\n  flipGreenChannel: 1\n");
        QVERIFY(bump.normalMap && bump.fromGreyscale && bump.flipGreen);
        QCOMPARE(bump.bumpiness, 0.1);
        const core::UnityTextureImport plain = core::UnityMaterials::textureImport(
            "TextureImporter:\n  bumpmap:\n    convertToNormalMap: 1\n  textureType: 0\n  flipGreenChannel: 1\n");
        QVERIFY(!plain.normalMap && !plain.fromGreyscale && !plain.flipGreen);
    }

    void unityDetailAndNormalMapsAreMade()
    {
        QTemporaryDir dir;
        const auto save = [&dir](const QString &name, QRgb fill, const QByteArray &meta = {}) {
            QImage image(4, 4, QImage::Format_ARGB32);
            image.fill(fill);
            const QString file = dir.filePath(name);
            if (!image.save(file))
                return QString();
            if (!meta.isEmpty()) {
                QFile out(file + QStringLiteral(".meta"));
                if (!out.open(QIODevice::WriteOnly) || out.write(meta) != meta.size())
                    return QString();
            }
            return file;
        };
        const QHash<QString, QString> assets{
            {QStringLiteral("ba5e"), save(QStringLiteral("base.png"), qRgba(100, 100, 100, 200))},
            {QStringLiteral("ffff"), save(QStringLiteral("white.png"), qRgba(255, 255, 255, 255))},
            {QStringLiteral("8888"), save(QStringLiteral("grey.png"), qRgba(128, 128, 128, 255))},
            {QStringLiteral("0a0a"), save(QStringLiteral("nomask.png"), qRgba(0, 0, 0, 0))},
            {QStringLiteral("a0a0"), save(QStringLiteral("normal.png"), qRgb(128, 200, 255), "textureType: 1\nflipGreenChannel: 1\n")},
            {QStringLiteral("f1a7"), save(QStringLiteral("flat.png"), qRgb(128, 128, 255), "textureType: 1\n")},
            {QStringLiteral("4e16"), save(QStringLiteral("height.png"), qRgb(90, 90, 90), "textureType: 1\nconvertToNormalMap: 1\n")}};
        for (const QString &file : assets)
            QVERIFY(!file.isEmpty());
        const auto material = [](const QByteArray &textures, const QByteArray &keywords = "_DETAIL_MULX2") {
            return core::UnityMaterials::parse("Material:\n  m_ShaderKeywords: " + keywords + "\n  m_SavedProperties:\n    m_TexEnvs:\n"
                                               + textures);
        };
        const auto slot = [](const char *name, const char *guid) {
            return QByteArray("    - ") + name + ":\n        m_Texture: {fileID: 2800000, guid: " + guid + ", type: 3}\n";
        };

        // White detail doubles the colour, grey leaves it as it is, and the mask's alpha holds it
        // back; the base map's alpha stays.
        const core::UnityMaterial doubled = material(slot("_MainTex", "ba5e") + slot("_DetailAlbedoMap", "ffff"));
        QVERIFY(ui::SurfaceMap::needed(doubled));
        const QImage brighter = ui::SurfaceMap::base(doubled, assets);
        QCOMPARE(brighter.size(), QSize(4, 4));
        QCOMPARE(qRed(brighter.pixel(1, 1)), 200);
        QCOMPARE(qAlpha(brighter.pixel(1, 1)), 200);
        const QImage same = ui::SurfaceMap::base(material(slot("_MainTex", "ba5e") + slot("_DetailAlbedoMap", "8888")), assets);
        QVERIFY(std::abs(qRed(same.pixel(2, 2)) - 100) <= 1);
        const QImage masked = ui::SurfaceMap::base(
            material(slot("_MainTex", "ba5e") + slot("_DetailAlbedoMap", "ffff") + slot("_DetailMask", "0a0a")), assets);
        QCOMPARE(qRed(masked.pixel(0, 3)), 100);
        // Tiled four times across: the made picture is big enough to show it.
        QByteArray tiled = slot("_DetailAlbedoMap", "ffff");
        tiled += "        m_Scale: {x: 4, y: 4}\n";
        QCOMPARE(ui::SurfaceMap::base(material(slot("_MainTex", "ba5e") + tiled), assets).size(), QSize(16, 16));
        QVERIFY(ui::SurfaceMap::base(material(slot("_MainTex", "ba5e")), assets).isNull());

        // Normal maps: one Qt can read as it is is left alone; green turned over is turned back.
        QVERIFY(ui::SurfaceMap::normal(material(slot("_BumpMap", "f1a7")), assets).isNull());
        const QImage flipped = ui::SurfaceMap::normal(material(slot("_BumpMap", "a0a0")), assets);
        QVERIFY(!flipped.isNull());
        QVERIFY(qGreen(flipped.pixel(1, 1)) < 128);
        // A flat height picture makes a flat normal map.
        const QImage fromHeight = ui::SurfaceMap::normal(material(slot("_BumpMap", "4e16")), assets);
        QCOMPARE(fromHeight.pixel(1, 1), qRgb(128, 128, 255));
        // A detail normal over a flat one: the detail's tilt shows.
        const QImage detailed = ui::SurfaceMap::normal(material(slot("_BumpMap", "f1a7") + slot("_DetailNormalMap", "a0a0")), assets);
        QVERIFY(qGreen(detailed.pixel(1, 1)) < 128);

        // Specular: green is the smoothness, from the specular map's alpha.
        const core::UnityMaterial specular = core::UnityMaterials::parse(
            "Material:\n  m_Shader: {fileID: 45, guid: 0000000000000000f000000000000000, type: 0}\n  m_SavedProperties:\n"
            "    m_TexEnvs:\n" + slot("_SpecGlossMap", "ba5e") + "    m_Floats:\n    - _GlossMapScale: 1\n");
        const QImage gloss = ui::SurfaceMap::make(specular, assets);
        QCOMPARE(qGreen(gloss.pixel(1, 1)), 200);
        QCOMPARE(qRed(gloss.pixel(1, 1)), 0);
    }

    void initTestCase();

    void markdownIsOfferedRenderedAndRemembered();
    void picturesCompareThreeWays();
    void photoshopFlattenedCopyIsRead();
    void photoshopPackedAndCmyk();
    void modelsOpenAgainAndAgainWithoutTrouble();
    void materialsShowOnABallInEveryMode();
    void modelsWearTheirUnityMaterials();
    void specularAndDetailedMaterialsShowOnABall();
    void skinnedFbxModelsStandWhereTheFilePutsThem();
    void animationsArePosedFromOutside();
    void theAnimationBarPlaysBothSidesTogether();
    void aHugeLineDoesNotFreezeTheViewer();

private:
    // A minimal Photoshop document: header, empty sections, then one plane of `width` x `height`
    // samples per channel. With `packed`, every row is run-length packed the way Photoshop does it.
    static QByteArray psd(int width, int height, quint16 mode, const QList<QByteArray> &planes, bool packed);
    // A solid PNG of one colour, as the bytes a diff would carry.
    static QByteArray solidPng(const QColor &color, int size = 64);
    // What the widget draws, at its own size.
    static QImage painted(QWidget &widget);
    // A skinned FBX, written the way exporters write one: a triangle placed 5 to the right and
    // 100 times its size, hung from a two-bone skeleton bound where it stands.
    static QString writeSkinnedFbx(const QString &folder);
    // A skinned glTF: the same triangle on two bones, with one animation, "Wave", that turns the
    // tip bone a quarter turn about Z over one second.
    static QString writeAnimatedGltf(const QString &folder);
    // A ModelLoader in a scene of its own, shown in `view`; null when Qt Quick 3D can't start.
    static ui::ModelLoader *loaderIn(QQuickView &view);
};

#if defined(_MSC_VER) && defined(_DEBUG)
namespace {

// Writes where a debug-library assertion came from to stderr, so a failure here names the code
// that caused it rather than only the library line that noticed.
int printStackOnAssert(int reportType, char *message, int *returnValue)
{
    if (reportType != _CRT_ASSERT)
        return FALSE;
    std::fprintf(stderr, "%s", message);
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    SymInitialize(process, nullptr, TRUE);
    void *frames[64];
    const USHORT count = CaptureStackBackTrace(0, 64, frames, nullptr);
    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512];
    auto *symbol = reinterpret_cast<SYMBOL_INFO *>(buffer);
    for (USHORT i = 0; i < count; ++i) {
        symbol->MaxNameLen = 511;
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        DWORD64 displacement = 0;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD lineDisplacement = 0;
        const DWORD64 address = reinterpret_cast<DWORD64>(frames[i]);
        const bool named = SymFromAddr(process, address, &displacement, symbol);
        const bool placed = SymGetLineFromAddr64(process, address, &lineDisplacement, &line);
        std::fprintf(stderr, "  #%02u %s  %s:%lu\n", i, named ? symbol->Name : "?", placed ? line.FileName : "",
                     placed ? line.LineNumber : 0ul);
    }
    std::fflush(stderr);
    *returnValue = 0;
    TerminateProcess(process, 3);
    return TRUE;
}

} // namespace
#endif

void TestPreview::initTestCase()
{
#if defined(_MSC_VER) && defined(_DEBUG)
    // A debug-library assertion must fail this test with a stack in the log, not sit in a dialog.
    _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, printStackOnAssert);
#endif
    if (core::ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");
    QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
}

QByteArray TestPreview::solidPng(const QColor &color, int size)
{
    QImage image(size, size, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QImage TestPreview::painted(QWidget &widget)
{
    QImage canvas(widget.size(), QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    widget.render(&painter);
    return canvas;
}

void TestPreview::markdownIsOfferedRenderedAndRemembered()
{
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings store(settingsDir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    app::AppSettings settings(store);

    ui::DiffView view(&settings);
    view.resize(600, 400);

    core::FileDiff diff;
    diff.kind = core::FileDiff::Kind::Text;
    diff.file.path = QStringLiteral("notes.md");
    diff.file.kind = core::ChangeKind::Modified;
    diff.afterData = "# Notes\n\nSomething **important**.\n";
    core::DiffHunk hunk;
    hunk.lines.append({core::DiffLine::Type::Added, QStringLiteral("# Notes"), 0, 1});
    diff.hunks.append(hunk);
    view.showDiff(diff);

    auto *rendered = view.findChild<QTextBrowser *>();
    QVERIFY(rendered);
    // Rendered by default: the heading is text on the page, not a line beginning with a hash.
    QVERIFY(rendered->isVisible() || rendered->toPlainText().contains(QStringLiteral("Notes")));
    QVERIFY(rendered->toPlainText().contains(QStringLiteral("important")));
    QVERIFY(!rendered->toPlainText().contains(QStringLiteral("**")));

    // The pair of buttons is there for a Markdown file...
    const QList<QToolButton *> buttons = view.findChildren<QToolButton *>();
    QToolButton *source = nullptr;
    for (QToolButton *button : buttons) {
        if (button->text() == QStringLiteral("Changes"))
            source = button;
    }
    QVERIFY(source);
    source->click();
    QVERIFY(!settings.showsRendered(QStringLiteral("md"), true));

    // ...and the choice is about the kind of file, so the next Markdown file opens the same way.
    ui::DiffView second(&settings);
    second.resize(600, 400);
    second.showDiff(diff);
    auto *secondRendered = second.findChild<QTextBrowser *>();
    QVERIFY(secondRendered);
    QVERIFY(!secondRendered->isVisibleTo(&second));

    // A file GitEase cannot render is not offered the choice at all.
    core::FileDiff plain = diff;
    plain.file.path = QStringLiteral("chapter-1.txt");
    plain.afterData.clear();
    view.showDiff(plain);
    for (QToolButton *button : buttons)
        QVERIFY(!button->isVisibleTo(&view));
}

void TestPreview::picturesCompareThreeWays()
{
    ui::ImageCompareView view;
    view.resize(640, 480);
    const QByteArray before = solidPng(QColor(255, 0, 0));
    const QByteArray after = solidPng(QColor(0, 0, 255));
    view.showImages(before, before.size(), after, after.size(), QStringLiteral("Before"), QStringLiteral("Now"));
    // Decoding happens off the UI thread; the view repaints when it lands.
    QTest::qWait(1500);

    QList<QToolButton *> buttons = view.findChildren<QToolButton *>();
    const auto buttonNamed = [&buttons](const QString &text) -> QToolButton * {
        for (QToolButton *button : buttons) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    };
    QToolButton *swipe = buttonNamed(QStringLiteral("Slide across"));
    QToolButton *onion = buttonNamed(QStringLiteral("Fade through"));
    QVERIFY(swipe);
    QVERIFY(onion);

    const QImage sideBySide = painted(view);
    swipe->click();
    const QImage sliding = painted(view);
    onion->click();
    const QImage faded = painted(view);

    // Side by side leaves a gap down the middle that the other two fill with picture.
    QVERIFY(sideBySide != sliding);
    QVERIFY(sliding != faded);

    // Fading through puts the new picture half-there over the old one, so the middle is neither
    // pure red nor pure blue.
    const QColor middle = faded.pixelColor(faded.width() / 2, faded.height() / 2 + 40);
    QVERIFY2(middle.red() > 40 && middle.blue() > 40,
             qPrintable(QStringLiteral("the faded middle was %1").arg(middle.name())));
}

QByteArray TestPreview::psd(int width, int height, quint16 mode, const QList<QByteArray> &planes, bool packed)
{
    QByteArray out("8BPS");
    const auto u16 = [&out](quint16 value) {
        char bytes[2];
        qToBigEndian(value, bytes);
        out.append(bytes, 2);
    };
    const auto u32 = [&out](quint32 value) {
        char bytes[4];
        qToBigEndian(value, bytes);
        out.append(bytes, 4);
    };
    u16(1);
    out.append(6, '\0');
    u16(quint16(planes.size()));
    u32(quint32(height));
    u32(quint32(width));
    u16(8);
    u16(mode);
    u32(0); // colour mode data
    u32(4); // image resources, which the reader must skip
    out.append("skip");
    u32(0); // layers
    u16(packed ? 1 : 0);
    if (!packed) {
        for (const QByteArray &plane : planes)
            out.append(plane);
        return out;
    }
    // Each row as one literal run: a count byte of width - 1, then the samples.
    for (qsizetype i = 0; i < planes.size() * height; ++i)
        u16(quint16(width + 1));
    for (const QByteArray &plane : planes) {
        for (int y = 0; y < height; ++y) {
            out.append(char(width - 1));
            out.append(plane.mid(y * width, width));
        }
    }
    return out;
}

void TestPreview::photoshopFlattenedCopyIsRead()
{
    // 2 x 1 pixels, red and half-transparent blue: three colour planes and the transparency.
    const QByteArray bytes = psd(2, 1, 3,
                                 {QByteArray("\xff\x00", 2), QByteArray("\x00\x00", 2), QByteArray("\x00\xff", 2),
                                  QByteArray("\xff\x80", 2)},
                                 false);
    // Through Qt's own picture loading, which is what the viewer and the thumbnails use.
    const QImage image = QImage::fromData(bytes, "psd");
    QCOMPARE(image.size(), QSize(2, 1));
    QCOMPARE(image.pixelColor(0, 0), QColor(255, 0, 0));
    QCOMPARE(image.pixelColor(1, 0), QColor(0, 0, 255, 128));
    // Without being told the format: recognised by its first bytes.
    QCOMPARE(QImage::fromData(bytes).size(), QSize(2, 1));

    // The size is known before decoding, which thumbnails depend on.
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "psd");
    QCOMPARE(reader.size(), QSize(2, 1));

    // Something that only starts like one is refused rather than drawn as noise.
    QVERIFY(QImage::fromData(bytes.left(40), "psd").isNull());
    QVERIFY(QImage::fromData(QByteArray("8BPS\0\1old", 9), "psd").isNull());
}

void TestPreview::photoshopPackedAndCmyk()
{
    // Run-length packed grey, the way Photoshop saves nearly every file.
    const QImage grey = QImage::fromData(psd(3, 2, 1, {QByteArray("\x00\x80\xff\x10\x20\x30", 6)}, true), "psd");
    QCOMPARE(grey.size(), QSize(3, 2));
    QCOMPARE(grey.pixelColor(1, 0), QColor(128, 128, 128));
    QCOMPARE(grey.pixelColor(2, 1), QColor(48, 48, 48));

    // CMYK stores ink inverted: 255 everywhere is white paper, and 0 in K is black.
    const QImage cmyk = QImage::fromData(psd(2, 1, 4,
                                             {QByteArray("\xff\xff", 2), QByteArray("\xff\xff", 2),
                                              QByteArray("\xff\xff", 2), QByteArray("\xff\x00", 2)},
                                             false),
                                         "psd");
    QCOMPARE(cmyk.pixelColor(0, 0), QColor(255, 255, 255));
    QCOMPARE(cmyk.pixelColor(1, 0), QColor(0, 0, 0));
}

void TestPreview::modelsOpenAgainAndAgainWithoutTrouble()
{
    // Found on screen 2026-09-29: opening a model in "All versions" tripped a debug assertion in
    // Qt Quick 3D's importer. Open, switch and clear models quickly, the way clicking through
    // snapshots does, and let every import and measurement finish.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto writeObj = [&dir](const QString &name, double height) {
        const QString path = dir.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return QString();
        file.write(QStringLiteral("v 0 0 0\nv 1 0 0\nv 1 %1 0\nv 0 %1 0\nv 0 0 1\nv 1 0 1\nv 1 %1 1\nv 0 %1 1\n"
                                  "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\nf 1 2 6\nf 1 6 5\n").arg(height).toUtf8());
        return path;
    };
    const QString chair = writeObj(QStringLiteral("chair.obj"), 1.0);
    const QString taller = writeObj(QStringLiteral("taller.obj"), 2.0);
    QVERIFY(!chair.isEmpty() && !taller.isEmpty());

    ui::ModelCompareView view;
    view.resize(640, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    for (int round = 0; round < 3; ++round) {
        view.showModels({}, chair, QStringLiteral("before"), QStringLiteral("now"));
        QTest::qWait(50);
        view.showModels(chair, taller, QStringLiteral("before"), QStringLiteral("now"));
        QTest::qWait(400);
        view.clear();
        view.showModels(taller, {}, QStringLiteral("before"), QStringLiteral("now"));
        QTest::qWait(400);
    }
    view.showModels(chair, taller, QStringLiteral("before"), QStringLiteral("now"));
    QTest::qWait(1500); // every import and measurement has run
    // No material and Light off swap or flatten the loaded parts' materials, and the edges come on
    // over them; Material and Light put them back.
    if (auto *modes = view.findChild<ui::SegmentedToggle *>()) {
        modes->setCurrentIndex(1);
        modes->setToggled(2, false);
        modes->setToggled(3, true);
        QTest::qWait(600);
        if (const QString shots = qEnvironmentVariable("GITEASE_SHOTS"); !shots.isEmpty())
            view.grab().save(QDir(shots).filePath(QStringLiteral("model-edges.png")));
        modes->setCurrentIndex(0);
        modes->setToggled(2, true);
        modes->setToggled(3, false);
        QTest::qWait(200);
    }

    // The line above the scene says how many triangles, vertices and parts each side has, so a
    // lighter model is seen to be lighter.
    QString summary;
    for (const QLabel *label : view.findChildren<QLabel *>()) {
        if (label->text().contains(core::L(QStringLiteral("modelCompare.stat.triangles"))))
            summary = label->text();
    }
    QVERIFY2(!summary.isEmpty(), "no stats line");
    QVERIFY(summary.contains(core::L(QStringLiteral("modelCompare.stat.vertices"))));
    QVERIFY(summary.contains(core::L(QStringLiteral("modelCompare.stat.parts"))));
    QVERIFY2(summary.contains(QStringLiteral("<b>6</b>")), qPrintable(summary)); // six triangles each side
}

QString TestPreview::writeSkinnedFbx(const QString &folder)
{
    const QString path = QDir(folder).filePath(QStringLiteral("skinned.fbx"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    // A bone's bind matrix (TransformLink) is where it stands; the mesh's (Transform) where the mesh does.
    const QByteArray placed = "100,0,0,0,0,100,0,0,0,0,100,0,5,0,0,1";
    const QByteArray tip = "100,0,0,0,0,100,0,0,0,0,100,0,5,100,0,1";
    const auto cluster = [&](int id, const char *name, const char *indexes, const QByteArray &link) {
        const int count = int(QByteArray(indexes).count(',')) + 1;
        QByteArray weights;
        for (int i = 0; i < count; ++i)
            weights += i ? ",1" : "1";
        return "\tDeformer: " + QByteArray::number(id) + ", \"SubDeformer::" + name + "\", \"Cluster\" {\n"
             + "\t\tIndexes: *" + QByteArray::number(count) + " { a: " + indexes + " }\n"
             + "\t\tWeights: *" + QByteArray::number(count) + " { a: " + weights + " }\n"
             + "\t\tTransform: *16 { a: " + placed + " }\n"
             + "\t\tTransformLink: *16 { a: " + link + " }\n\t}\n";
    };
    const auto model = [](int id, const char *name, const char *kind, const char *translation, const char *scale) {
        return "\tModel: " + QByteArray::number(id) + ", \"Model::" + name + "\", \"" + kind + "\" {\n"
             + "\t\tProperties70: {\n"
             + "\t\t\tP: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\"," + translation + "\n"
             + "\t\t\tP: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\"," + scale + "\n\t\t}\n\t}\n";
    };
    file.write("; FBX 7.4.0 project file\nFBXHeaderExtension: {\n\tFBXHeaderVersion: 1003\n\tFBXVersion: 7400\n}\n"
               "Objects: {\n"
               "\tGeometry: 100, \"Geometry::Body\", \"Mesh\" {\n"
               "\t\tVertices: *9 { a: 0,0,0,1,0,0,0,2,0 }\n"
               "\t\tPolygonVertexIndex: *3 { a: 0,1,-3 }\n\t}\n");
    file.write(model(200, "Body", "Mesh", "5,0,0", "100,100,100"));
    file.write(model(300, "Root", "LimbNode", "5,0,0", "100,100,100"));
    file.write(model(301, "Tip", "LimbNode", "0,1,0", "1,1,1"));
    file.write("\tDeformer: 400, \"Deformer::Skin\", \"Skin\" {\n\t}\n");
    file.write(cluster(401, "Root", "0,1", placed));
    file.write(cluster(402, "Tip", "2", tip));
    file.write("}\nConnections: {\n"
               "\tC: \"OO\",200,0\n\tC: \"OO\",100,200\n\tC: \"OO\",300,0\n\tC: \"OO\",301,300\n"
               "\tC: \"OO\",400,100\n\tC: \"OO\",401,400\n\tC: \"OO\",402,400\n"
               "\tC: \"OO\",300,401\n\tC: \"OO\",301,402\n}\n");
    return path;
}

QString TestPreview::writeAnimatedGltf(const QString &folder)
{
    QByteArray buffer;
    const auto floats = [&buffer](std::initializer_list<float> values) {
        const qsizetype at = buffer.size();
        for (const float value : values) {
            const quint32 bits = std::bit_cast<quint32>(value);
            char bytes[4];
            qToLittleEndian(bits, bytes);
            buffer.append(bytes, 4);
        }
        return at;
    };
    const qsizetype positions = floats({0, 0, 0, 1, 0, 0, 0, 2, 0});
    const qsizetype joints = buffer.size();
    buffer.append(QByteArray::fromHex("000000000000000001000000"));
    const qsizetype weights = floats({1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});
    const qsizetype bindPoses = floats({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
                                        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1});
    const qsizetype times = floats({0, 1});
    const qsizetype turns = floats({0, 0, 0, 1, 0, 0, 0.70710678f, 0.70710678f});

    QJsonArray views;
    QJsonArray accessors;
    const auto accessor = [&](qsizetype offset, qsizetype length, int componentType, int count, const char *type,
                              const QJsonObject &extra = {}) {
        views.append(QJsonObject{{QStringLiteral("buffer"), 0}, {QStringLiteral("byteOffset"), offset},
                                 {QStringLiteral("byteLength"), length}});
        QJsonObject object = extra;
        object.insert(QStringLiteral("bufferView"), views.size() - 1);
        object.insert(QStringLiteral("componentType"), componentType);
        object.insert(QStringLiteral("count"), count);
        object.insert(QStringLiteral("type"), QString::fromLatin1(type));
        accessors.append(object);
        return accessors.size() - 1;
    };
    const int position = accessor(positions, 36, 5126, 3, "VEC3",
                                  {{QStringLiteral("min"), QJsonArray{0, 0, 0}}, {QStringLiteral("max"), QJsonArray{1, 2, 0}}});
    const int joint = accessor(joints, 12, 5121, 3, "VEC4");
    const int weight = accessor(weights, 48, 5126, 3, "VEC4");
    const int bind = accessor(bindPoses, 128, 5126, 2, "MAT4");
    const int time = accessor(times, 8, 5126, 2, "SCALAR", {{QStringLiteral("min"), QJsonArray{0}}, {QStringLiteral("max"), QJsonArray{1}}});
    const int turn = accessor(turns, 32, 5126, 2, "VEC4");

    const QJsonObject gltf{
        {QStringLiteral("asset"), QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")}}},
        {QStringLiteral("scene"), 0},
        {QStringLiteral("scenes"), QJsonArray{QJsonObject{{QStringLiteral("nodes"), QJsonArray{0, 2}}}}},
        {QStringLiteral("nodes"),
         QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Root")}, {QStringLiteral("children"), QJsonArray{1}}},
                    QJsonObject{{QStringLiteral("name"), QStringLiteral("Tip")}, {QStringLiteral("translation"), QJsonArray{0, 1, 0}}},
                    QJsonObject{{QStringLiteral("name"), QStringLiteral("Body")}, {QStringLiteral("mesh"), 0}, {QStringLiteral("skin"), 0}}}},
        {QStringLiteral("meshes"),
         QJsonArray{QJsonObject{{QStringLiteral("primitives"),
                                 QJsonArray{QJsonObject{{QStringLiteral("attributes"),
                                                         QJsonObject{{QStringLiteral("POSITION"), position},
                                                                     {QStringLiteral("JOINTS_0"), joint},
                                                                     {QStringLiteral("WEIGHTS_0"), weight}}}}}}}}},
        {QStringLiteral("skins"),
         QJsonArray{QJsonObject{{QStringLiteral("joints"), QJsonArray{0, 1}}, {QStringLiteral("inverseBindMatrices"), bind}}}},
        {QStringLiteral("animations"),
         QJsonArray{QJsonObject{
             {QStringLiteral("name"), QStringLiteral("Wave")},
             {QStringLiteral("samplers"), QJsonArray{QJsonObject{{QStringLiteral("input"), time}, {QStringLiteral("output"), turn}}}},
             {QStringLiteral("channels"),
              QJsonArray{QJsonObject{{QStringLiteral("sampler"), 0},
                                     {QStringLiteral("target"), QJsonObject{{QStringLiteral("node"), 1}, {QStringLiteral("path"), QStringLiteral("rotation")}}}}}}}}},
        {QStringLiteral("accessors"), accessors},
        {QStringLiteral("bufferViews"), views},
        {QStringLiteral("buffers"),
         QJsonArray{QJsonObject{{QStringLiteral("byteLength"), buffer.size()},
                                {QStringLiteral("uri"), QStringLiteral("data:application/octet-stream;base64,")
                                                            + QString::fromLatin1(buffer.toBase64())}}}},
    };
    const QString path = QDir(folder).filePath(QStringLiteral("waving.gltf"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(QJsonDocument(gltf).toJson());
    return path;
}

ui::ModelLoader *TestPreview::loaderIn(QQuickView &view)
{
    ui::ModelLoader::registerTypes();
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(200, 200);
    QQmlComponent component(view.engine());
    component.setData("import QtQuick\nimport QtQuick3D\nimport GitEase.Models\n"
                      "View3D { property alias loader: l; PerspectiveCamera { z: 600 } ModelLoader { id: l } }",
                      QUrl());
    auto *scene = qobject_cast<QQuickItem *>(component.create());
    if (!scene) {
        qWarning().noquote() << component.errorString();
        return nullptr;
    }
    view.setContent(QUrl(), &component, scene);
    view.show();
    return scene->property("loader").value<ui::ModelLoader *>();
}

void TestPreview::skinnedFbxModelsStandWhereTheFilePutsThem()
{
    // Found 2026-10-19: a skinned FBX showed tiny, turned and at the origin, because Qt draws a
    // skinned model by its bones alone and assimp's FBX bind poses leave out where the model
    // stands. Each bone in its rest pose, times its bind pose, must now give the model's own
    // placement, as it does for a glTF file.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeSkinnedFbx(dir.path());
    QVERIFY(!path.isEmpty());
    QQuickView view;
    ui::ModelLoader *loader = loaderIn(view);
    QVERIFY(loader);
    loader->setSource(QUrl::fromLocalFile(path));
    QCOMPARE(loader->status(), ui::ModelLoader::Status::Success);
    QCOMPARE(loader->boneCount(), 2);
    QCOMPARE(loader->boneLines().size(), 2); // one line, from the root bone to the tip

    int skinned = 0;
    for (QQuick3DModel *model : loader->findChildren<QQuick3DModel *>()) {
        QQuick3DSkin *skin = model->skin();
        if (!skin)
            continue;
        ++skinned;
        QQmlListProperty<QQuick3DNode> joints = skin->joints();
        const QList<QMatrix4x4> poses = skin->inverseBindPoses();
        QCOMPARE(poses.size(), joints.count(&joints));
        const QMatrix4x4 placement = model->sceneTransform();
        QVERIFY(!placement.isIdentity());
        for (int i = 0; i < poses.size(); ++i) {
            const QMatrix4x4 drawn = joints.at(&joints, i)->sceneTransform() * poses[i];
            for (int cell = 0; cell < 16; ++cell)
                QVERIFY2(std::abs(drawn.constData()[cell] - placement.constData()[cell]) < 1e-3f, qPrintable(QString::number(cell)));
        }
    }
    QCOMPARE(skinned, 1);
}

void TestPreview::animationsArePosedFromOutside()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeAnimatedGltf(dir.path());
    QVERIFY(!path.isEmpty());
    QQuickView view;
    ui::ModelLoader *loader = loaderIn(view);
    QVERIFY(loader);
    loader->setSource(QUrl::fromLocalFile(path));
    QCOMPARE(loader->status(), ui::ModelLoader::Status::Success);
    QCOMPARE(loader->animations(), QStringList{QStringLiteral("Wave")});
    QCOMPARE(loader->boneCount(), 2);

    // Nothing moves until an animation is chosen: the tip stands straight up from the root.
    const auto tipEnd = [loader] {
        const QList<QVector3D> lines = loader->boneLines();
        return lines.size() == 2 ? lines[1] : QVector3D(-99, -99, -99);
    };
    QTest::qWait(300);
    QVERIFY(qFuzzyCompare(tipEnd(), QVector3D(0, 1, 0)));
    QCOMPARE(loader->animationLength(), 0.0);

    // Chosen and posed at its end, the tip has turned a quarter turn, which moves no bone joint
    // but turns the tip; half way it is half turned. The length is the file's, in milliseconds.
    QSignalSpy posed(loader, &ui::ModelLoader::posed);
    loader->setAnimation(QStringLiteral("Wave"));
    QVERIFY(std::abs(loader->animationLength() - 1000.0) < 1.0);
    const auto tipTurn = [loader] {
        // The tip is the bone standing one up from the root.
        for (QQuick3DNode *node : loader->findChildren<QQuick3DNode *>()) {
            if (qFuzzyCompare(node->position(), QVector3D(0, 1, 0)))
                return node->eulerRotation().z();
        }
        return -999.0f;
    };
    loader->setTime(500);
    QVERIFY2(std::abs(tipTurn() - 45.0f) < 1.0f, qPrintable(QString::number(tipTurn())));
    loader->setTime(5000); // past the end it rests on the last frame
    QVERIFY2(std::abs(tipTurn() - 90.0f) < 1.0f, qPrintable(QString::number(tipTurn())));
    QVERIFY(posed.count() >= 3);

    // Back to the rest pose: the tip stands straight again, and stays so whatever the time.
    loader->setAnimation(QString());
    QVERIFY2(std::abs(tipTurn()) < 0.01f, qPrintable(QString::number(tipTurn())));
    loader->setTime(250);
    QVERIFY2(std::abs(tipTurn()) < 0.01f, qPrintable(QString::number(tipTurn())));
}

void TestPreview::theAnimationBarPlaysBothSidesTogether()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString waving = writeAnimatedGltf(dir.path());
    const QString skinned = writeSkinnedFbx(dir.path());
    ui::ModelCompareView view;
    view.resize(640, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *scene = view.findChild<QQuickWidget *>();
    QVERIFY(scene && scene->rootObject());
    QQuickItem *root = scene->rootObject();

    // A model with an animation plays it at once, on both sides, with the bar under the scene.
    view.showModels(waving, waving, QStringLiteral("before"), QStringLiteral("now"));
    QTRY_COMPARE(root->property("animationName").toString(), QStringLiteral("Wave"));
    QVERIFY(root->property("playing").toBool());
    QTRY_VERIFY(root->property("animationTime").toReal() > 0);
    const QList<ui::ModelLoader *> loaders = root->findChildren<ui::ModelLoader *>();
    QVERIFY(loaders.size() >= 2);
    for (const ui::ModelLoader *loader : loaders) {
        if (loader->status() == ui::ModelLoader::Status::Success)
            QCOMPARE(loader->animation(), QStringLiteral("Wave"));
    }
    QToolButton *bones = nullptr;
    for (QToolButton *button : view.findChildren<QToolButton *>()) {
        if (button->text() == core::L(QStringLiteral("modelCompare.bones")))
            bones = button;
    }
    QVERIFY(bones && bones->isVisibleTo(&view));
    bones->setChecked(true);
    QVERIFY(root->property("showBones").toBool());
    QTest::qWait(300);
    if (const QString shots = qEnvironmentVariable("GITEASE_SHOTS"); !shots.isEmpty())
        view.grab().save(QDir(shots).filePath(QStringLiteral("model-animation.png")));
    bones->setChecked(false);

    // The summary counts the bones and animations.
    QString summary;
    for (const QLabel *label : view.findChildren<QLabel *>()) {
        if (label->text().contains(core::L(QStringLiteral("modelCompare.stat.triangles"))))
            summary = label->text();
    }
    QTRY_VERIFY2(summary.contains(core::L(QStringLiteral("modelCompare.stat.bones"))), qPrintable(summary));

    // A model without animations hides the play button but keeps the bones.
    view.showModels({}, skinned, QStringLiteral("before"), QStringLiteral("now"));
    QTRY_COMPARE(root->property("animationNames").toStringList(), QStringList());
    QCOMPARE(root->property("animationName").toString(), QString());
    QTRY_VERIFY(bones->isVisibleTo(&view));
    if (const QString shots = qEnvironmentVariable("GITEASE_SHOTS"); !shots.isEmpty()) {
        bones->setChecked(true);
        QTest::qWait(300);
        view.grab().save(QDir(shots).filePath(QStringLiteral("model-skinned-fbx.png")));
        bones->setChecked(false);
    }
    view.clear();
}

void TestPreview::materialsShowOnABallInEveryMode()
{
    // A Unity material on a ball, before and now, with its texture found through its id; and the
    // Lit / Unlit / No material switch for models and balls alike. Saves a picture of each mode when
    // GITEASE_SHOTS names a folder, for looking at.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage checker(64, 64, QImage::Format_RGB32);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            checker.setPixel(x, y, ((x / 8 + y / 8) % 2) ? qRgb(220, 140, 40) : qRgb(60, 40, 30));
    const QString texture = dir.filePath(QStringLiteral("T_Checker.png"));
    QVERIFY(checker.save(texture));
    core::UnityMaterial before;
    before.ok = true;
    before.baseColor = {0.4, 0.6, 1.0, 1.0};
    core::UnityMaterial after = before;
    after.baseColor = {1, 1, 1, 1};
    after.baseMap.guid = QStringLiteral("abc");
    after.baseMap.scale = QPointF(2, 2);
    after.metallic = 0.6;

    ui::ModelCompareView view;
    view.resize(720, 420);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    view.showMaterials(before, after, {{QStringLiteral("abc"), texture}}, QStringLiteral("before"), QStringLiteral("now"));
    QTest::qWait(800);
    auto *scene = view.findChild<QQuickWidget *>();
    QVERIFY(scene && scene->rootObject());
    QVERIFY(scene->rootObject()->property("afterSphere").isValid());
    QCOMPARE(scene->rootObject()->property("afterSource").toUrl(), QUrl());
    const QString shots = qEnvironmentVariable("GITEASE_SHOTS");
    auto *modes = view.findChild<ui::SegmentedToggle *>();
    QVERIFY(modes);
    // Material or No material, each with the light on or off and the edges on or off.
    for (int surface = 0; surface < 2; ++surface) {
        modes->setCurrentIndex(surface);
        for (const bool light : {true, false}) {
            modes->setToggled(2, light);
            for (const bool wire : {false, true}) {
                modes->setToggled(3, wire);
                QTest::qWait(300);
                QCOMPARE(scene->rootObject()->property("useMaterials").toBool(), surface == 0);
                QCOMPARE(scene->rootObject()->property("lit").toBool(), light);
                QCOMPARE(scene->rootObject()->property("wireframe").toBool(), wire);
                if (!shots.isEmpty())
                    view.grab().save(QDir(shots).filePath(QStringLiteral("material-%1%2%3.png").arg(surface).arg(light ? "L" : "").arg(wire ? "W" : "")));
            }
        }
    }
    modes->setCurrentIndex(0);
    modes->setToggled(2, true);
    modes->setToggled(3, false);
}

void TestPreview::modelsWearTheirUnityMaterials()
{
    // A model in a Unity project wears the .mat its .meta assigns, drawn the way that material's
    // own shader draws it: here a hand-written shader whose [MainColor] is "_Tint", which the
    // material never changed, so the shader's red default shows.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&dir](const QString &name, const QByteArray &text) {
        QFile file(dir.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
    };
    QVERIFY(write(QStringLiteral("Rock.obj"), "mtllib Rock.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nusemtl M_Rock\nf 1 2 3\nf 1 3 4\n"));
    QVERIFY(write(QStringLiteral("Rock.mtl"), "newmtl M_Rock\nKd 1 1 1\n"));
    QVERIFY(write(QStringLiteral("Rock.obj.meta"), "fileFormatVersion: 2\nguid: 11111111111111111111111111111111\nModelImporter:\n"
                                                   "  externalObjects:\n  - first:\n      type: UnityEngine:Material\n"
                                                   "      assembly: UnityEngine.CoreModule\n      name: M_Rock\n"
                                                   "    second: {fileID: 2100000, guid: 22222222222222222222222222222222, type: 2}\n"
                                                   "  materials:\n    materialImportMode: 2\n"));
    QVERIFY(write(QStringLiteral("Stone.mat"), "%YAML 1.1\n--- !u!21 &2100000\nMaterial:\n  m_Name: Stone\n"
                                               "  m_Shader: {fileID: 4800000, guid: 33333333333333333333333333333333, type: 3}\n"
                                               "  m_SavedProperties:\n    m_TexEnvs: []\n    m_Floats: []\n    m_Colors: []\n"));
    QVERIFY(write(QStringLiteral("Stone.mat.meta"), "fileFormatVersion: 2\nguid: 22222222222222222222222222222222\n"));
    QVERIFY(write(QStringLiteral("Tinted.shader"), "Shader \"Custom/Tinted\"\n{\n    Properties\n    {\n"
                                                   "        [MainColor] _Tint (\"Tint\", Color) = (1, 0, 0, 1)\n    }\n}\n"));
    QVERIFY(write(QStringLiteral("Tinted.shader.meta"), "fileFormatVersion: 2\nguid: 33333333333333333333333333333333\n"));

    const QString rock = dir.filePath(QStringLiteral("Rock.obj"));
    ui::ModelCompareView view;
    view.resize(640, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    view.setUnityProject(rock, core::UnityMaterials::assetsByGuid(dir.path()));
    view.showModels({}, rock, QStringLiteral("before"), QStringLiteral("now"));
    QQuickItem *root = view.findChild<QQuickWidget *>()->rootObject();
    QVERIFY(root);
    const auto shownColour = [root]() -> QColor {
        for (QQuick3DModel *model : root->findChildren<QQuick3DModel *>()) {
            QQmlListProperty<QQuick3DMaterial> materials = model->materials();
            QQuick3DMaterial *first = materials.count(&materials) > 0 ? materials.at(&materials, 0) : nullptr;
            if (model->visible() && first && QString::fromLatin1(first->metaObject()->className()).startsWith(QLatin1StringView("LookMaterial")))
                return first->property("baseColor").value<QColor>();
        }
        return {};
    };
    QTRY_COMPARE(shownColour(), QColor(Qt::red));
    if (const QString shots = qEnvironmentVariable("GITEASE_SHOTS"); !shots.isEmpty())
        view.grab().save(QDir(shots).filePath(QStringLiteral("model-unity-material.png")));
    view.clear();
}

void TestPreview::aHugeLineDoesNotFreezeTheViewer()
{
    // Found 2026-10-05 on a Unity font asset: one line of millions of characters (its atlas) froze the
    // window for minutes while the viewer laid it out. Such a line is shown cut, at once.
    core::DiffHunk hunk;
    hunk.oldStart = 1;
    hunk.newStart = 1;
    hunk.lines.append({core::DiffLine::Type::Added, QString(3000000, QLatin1Char('a')), 0, 1});
    hunk.lines.append({core::DiffLine::Type::Added, QStringLiteral("m_Name: Exo2"), 0, 2});
    ui::TextDiffView view;
    view.resize(600, 400);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QElapsedTimer took;
    took.start();
    view.showHunks({hunk}, false);
    QTest::qWait(50);
    QVERIFY2(took.elapsed() < 1500, qPrintable(QStringLiteral("took %1 ms").arg(took.elapsed())));
    QVERIFY(view.toPlainText().size() < 10000);
    QVERIFY(view.toPlainText().contains(QStringLiteral("m_Name: Exo2")));
}

void TestPreview::specularAndDetailedMaterialsShowOnABall()
{
    // A Specular workflow material is drawn with Qt's specular-glossy material, a metallic one with
    // its detail albedo laid over the base map in the background. Saves a picture when GITEASE_SHOTS
    // names a folder.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage checker(64, 64, QImage::Format_ARGB32);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            checker.setPixel(x, y, ((x / 8 + y / 8) % 2) ? qRgba(200, 200, 200, 255) : qRgba(40, 40, 40, 120));
    QImage stripes(16, 16, QImage::Format_RGB32);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            stripes.setPixel(x, y, x < 8 ? qRgb(255, 255, 255) : qRgb(40, 40, 40));
    QVERIFY(checker.save(dir.filePath(QStringLiteral("checker.png"))));
    QVERIFY(stripes.save(dir.filePath(QStringLiteral("stripes.png"))));
    const QHash<QString, QString> assets{{QStringLiteral("c0c0"), dir.filePath(QStringLiteral("checker.png"))},
                                         {QStringLiteral("5757"), dir.filePath(QStringLiteral("stripes.png"))}};
    const core::UnityMaterial detailed = core::UnityMaterials::parse(
        "Material:\n  m_ShaderKeywords: _DETAIL_MULX2\n  m_SavedProperties:\n    m_TexEnvs:\n"
        "    - _MainTex:\n        m_Texture: {fileID: 2800000, guid: c0c0, type: 3}\n"
        "    - _DetailAlbedoMap:\n        m_Texture: {fileID: 2800000, guid: 5757, type: 3}\n        m_Scale: {x: 6, y: 6}\n"
        "    m_Floats:\n    - _Glossiness: 0.6\n");
    const core::UnityMaterial specular = core::UnityMaterials::parse(
        "Material:\n  m_Shader: {fileID: 45, guid: 0000000000000000f000000000000000, type: 0}\n  m_SavedProperties:\n"
        "    m_TexEnvs:\n    - _SpecGlossMap:\n        m_Texture: {fileID: 2800000, guid: c0c0, type: 3}\n"
        "    m_Floats:\n    - _GlossMapScale: 1\n    m_Colors:\n    - _Color: {r: 0.2, g: 0.3, b: 0.8, a: 1}\n");
    QVERIFY(specular.specular);

    ui::ModelCompareView view;
    view.resize(720, 420);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    view.showMaterials(detailed, specular, assets, QStringLiteral("before"), QStringLiteral("now"));
    QQuickItem *root = view.findChild<QQuickWidget *>()->rootObject();
    QVERIFY(root);
    const auto shownKinds = [root] {
        QStringList kinds;
        for (QQuick3DModel *model : root->findChildren<QQuick3DModel *>()) {
            QQmlListProperty<QQuick3DMaterial> materials = model->materials();
            QQuick3DMaterial *first = materials.count(&materials) > 0 ? materials.at(&materials, 0) : nullptr;
            if (model->visible() && first)
                kinds << QString::fromLatin1(first->metaObject()->className()).section(QLatin1Char('_'), 0, 0);
        }
        return kinds;
    };
    QTRY_VERIFY(shownKinds().contains(QStringLiteral("SpecularLookMaterial")));
    QVERIFY(shownKinds().contains(QStringLiteral("LookMaterial")));
    // The made base map, with the detail over it, replaces the file's.
    QTRY_VERIFY(root->property("beforeSphere").toMap().value(QStringLiteral("baseMap")).toUrl().toLocalFile()
                != dir.filePath(QStringLiteral("checker.png")));
    QTRY_VERIFY(!root->property("afterSphere").toMap().value(QStringLiteral("surfaceMap")).toUrl().isEmpty());
    QTest::qWait(500);
    if (const QString shots = qEnvironmentVariable("GITEASE_SHOTS"); !shots.isEmpty())
        view.grab().save(QDir(shots).filePath(QStringLiteral("material-specular-detail.png")));
    view.clear();
}

QTEST_MAIN(TestPreview)
#include "tst_preview.moc"
