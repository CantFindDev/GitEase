#include "core/preview/UnityMaterial.h"

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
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

    enum class Section { None, Textures, Floats, Colors };
    Section section = Section::None;
    QString textureName; // the texture slot whose m_Texture / m_Scale / m_Offset lines follow
    QHash<QString, UnityTexture> textures;
    QHash<QString, double> floats;
    QHash<QString, UnityColor> colors;
    static const QRegularExpression entry(QStringLiteral(R"(^\s*-\s*(_\w+)\s*:\s*(.*)$)"));
    static const QRegularExpression field(QStringLiteral(R"(^\s*(\w+)\s*:\s*(.*)$)"));

    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1StringView("m_Name:")) && material.name.isEmpty())
            material.name = trimmed.mid(7).trimmed();
        else if (trimmed == QLatin1StringView("m_TexEnvs:"))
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

    // The first of each list of names that the material has, in the order Unity's pipelines use them.
    const auto texture = [&textures](std::initializer_list<const char *> names) {
        for (const char *name : names) {
            const UnityTexture found = textures.value(QString::fromLatin1(name));
            if (!found.guid.isEmpty())
                return found;
        }
        return UnityTexture{};
    };
    const auto number = [&floats](std::initializer_list<const char *> names, double fallback) {
        for (const char *name : names) {
            if (floats.contains(QString::fromLatin1(name)))
                return floats.value(QString::fromLatin1(name));
        }
        return fallback;
    };
    const auto colour = [&colors](std::initializer_list<const char *> names, UnityColor fallback) {
        for (const char *name : names) {
            if (colors.contains(QString::fromLatin1(name)))
                return colors.value(QString::fromLatin1(name));
        }
        return fallback;
    };
    material.baseColor = colour({"_BaseColor", "_Color"}, {});
    material.baseMap = texture({"_BaseMap", "_BaseColorMap", "_MainTex"});
    material.normalMap = texture({"_BumpMap", "_NormalMap"});
    material.normalStrength = number({"_BumpScale", "_NormalScale"}, 1.0);
    material.emission = colour({"_EmissionColor", "_EmissiveColor"}, {0.0, 0.0, 0.0, 1.0});
    material.emissionMap = texture({"_EmissionMap", "_EmissiveColorMap"});
    material.metallic = std::clamp(number({"_Metallic"}, 0.0), 0.0, 1.0);
    material.smoothness = std::clamp(number({"_Smoothness", "_Glossiness"}, 0.5), 0.0, 1.0);
    material.metallicMap = texture({"_MetallicGlossMap", "_MaskMap"});
    material.ok = true;
    return material;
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

} // namespace gitease::core
