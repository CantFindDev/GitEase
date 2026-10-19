#include "core/preview/FileKinds.h"

#include "core/preview/ShaderGraph.h"
#include "core/preview/UnityMaterial.h"

#include "core/i18n/Localization.h"
#include "core/model/BringBack.h"
#include "core/parsing/DiffParser.h"

#include <QHash>
#include <QLocale>

#include <algorithm>

namespace gitease::core {

QString fileEnding(const QString &path)
{
    const QString name = path.section(QLatin1Char('/'), -1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        return {};
    return name.mid(dot + 1).toLower();
}

FileCategory categoryFor(const QString &path)
{
    using C = FileCategory;
    static const QHash<QString, FileCategory> byEnding{
        {QStringLiteral("png"), C::Picture}, {QStringLiteral("jpg"), C::Picture}, {QStringLiteral("jpeg"), C::Picture},
        {QStringLiteral("gif"), C::Picture}, {QStringLiteral("bmp"), C::Picture}, {QStringLiteral("webp"), C::Picture},
        {QStringLiteral("tif"), C::Picture}, {QStringLiteral("tiff"), C::Picture}, {QStringLiteral("svg"), C::Picture},
        {QStringLiteral("psd"), C::Picture}, {QStringLiteral("psb"), C::Picture}, {QStringLiteral("ai"), C::Picture},
        {QStringLiteral("xcf"), C::Picture}, {QStringLiteral("kra"), C::Picture}, {QStringLiteral("clip"), C::Picture},
        {QStringLiteral("tga"), C::Picture}, {QStringLiteral("exr"), C::Picture}, {QStringLiteral("hdr"), C::Picture},
        {QStringLiteral("mp4"), C::Video}, {QStringLiteral("mov"), C::Video}, {QStringLiteral("avi"), C::Video},
        {QStringLiteral("mkv"), C::Video}, {QStringLiteral("webm"), C::Video}, {QStringLiteral("m4v"), C::Video},
        {QStringLiteral("wmv"), C::Video}, {QStringLiteral("mpg"), C::Video}, {QStringLiteral("mpeg"), C::Video},
        {QStringLiteral("stl"), C::Model}, {QStringLiteral("ply"), C::Model}, {QStringLiteral("dae"), C::Model},
        {QStringLiteral("blend"), C::Model}, {QStringLiteral("fbx"), C::Model}, {QStringLiteral("obj"), C::Model},
        {QStringLiteral("gltf"), C::Model}, {QStringLiteral("glb"), C::Model}, {QStringLiteral("usd"), C::Model},
        {QStringLiteral("usdz"), C::Model}, {QStringLiteral("max"), C::Model}, {QStringLiteral("ma"), C::Model},
        {QStringLiteral("mb"), C::Model},
        {QStringLiteral("wav"), C::Audio}, {QStringLiteral("mp3"), C::Audio}, {QStringLiteral("ogg"), C::Audio},
        {QStringLiteral("flac"), C::Audio}, {QStringLiteral("aif"), C::Audio}, {QStringLiteral("aiff"), C::Audio},
        {QStringLiteral("m4a"), C::Audio},
        {QStringLiteral("txt"), C::Text}, {QStringLiteral("md"), C::Text}, {QStringLiteral("markdown"), C::Text},
        {QStringLiteral("rtf"), C::Text}, {QStringLiteral("doc"), C::Text}, {QStringLiteral("docx"), C::Text},
        {QStringLiteral("pdf"), C::Text}, {QStringLiteral("fountain"), C::Text},
        {QStringLiteral("cpp"), C::Code}, {QStringLiteral("h"), C::Code}, {QStringLiteral("hpp"), C::Code},
        {QStringLiteral("c"), C::Code}, {QStringLiteral("py"), C::Code}, {QStringLiteral("js"), C::Code},
        {QStringLiteral("ts"), C::Code}, {QStringLiteral("json"), C::Code}, {QStringLiteral("cs"), C::Code},
        {QStringLiteral("html"), C::Code}, {QStringLiteral("css"), C::Code}, {QStringLiteral("sh"), C::Code},
        {QStringLiteral("xml"), C::Code}, {QStringLiteral("yaml"), C::Code}, {QStringLiteral("yml"), C::Code},
        {QStringLiteral("lua"), C::Code}, {QStringLiteral("gd"), C::Code}, {QStringLiteral("shader"), C::Code},
        {QStringLiteral("zip"), C::Archive}, {QStringLiteral("rar"), C::Archive}, {QStringLiteral("7z"), C::Archive},
        {QStringLiteral("tar"), C::Archive}, {QStringLiteral("gz"), C::Archive}, {QStringLiteral("unitypackage"), C::Archive},
    };
    return byEnding.value(fileEnding(path), C::Other);
}

QString kindName(const QString &path)
{
    const QString ending = fileEnding(path);
    if (ending.isEmpty())
        return L(QStringLiteral("kinds.noEnding"));
    if (Localization::instance().has(QStringLiteral("kinds.named.%1").arg(ending)))
        return L(QStringLiteral("kinds.named.%1").arg(ending));
    static const QHash<FileCategory, QString> byCategory{
        {FileCategory::Picture, QStringLiteral("picture")}, {FileCategory::Video, QStringLiteral("video")},
        {FileCategory::Model, QStringLiteral("model")},     {FileCategory::Audio, QStringLiteral("audio")},
        {FileCategory::Text, QStringLiteral("text")},       {FileCategory::Code, QStringLiteral("code")},
        {FileCategory::Archive, QStringLiteral("archive")}, {FileCategory::Other, QStringLiteral("other")},
    };
    return L(QStringLiteral("kinds.category.%1").arg(byCategory.value(categoryFor(path))),
             {{QStringLiteral("ending"), ending.toUpper()}});
}

bool isUnrealAsset(const QString &path)
{
    const QString ending = fileEnding(path);
    return ending == QLatin1StringView("uasset") || ending == QLatin1StringView("umap");
}

bool mayHaveThumbnail(const QString &path)
{
    const FileCategory category = categoryFor(path);
    return category == FileCategory::Picture || category == FileCategory::Video || category == FileCategory::Model
        || isUnrealAsset(path);
}

QString unrealKindOf(const QString &assetClass)
{
    static const QList<std::pair<QLatin1StringView, QLatin1StringView>> byClass{
        {QLatin1StringView("World"), QLatin1StringView("level")},
        {QLatin1StringView("AnimBlueprint"), QLatin1StringView("animation")},
        {QLatin1StringView("WidgetBlueprint"), QLatin1StringView("interface")},
        {QLatin1StringView("Blueprint"), QLatin1StringView("blueprint")},
        {QLatin1StringView("Material"), QLatin1StringView("material")},
        {QLatin1StringView("MaterialInstanceConstant"), QLatin1StringView("material")},
        {QLatin1StringView("MaterialFunction"), QLatin1StringView("material")},
        {QLatin1StringView("StaticMesh"), QLatin1StringView("mesh")},
        {QLatin1StringView("SkeletalMesh"), QLatin1StringView("mesh")},
        {QLatin1StringView("Skeleton"), QLatin1StringView("skeleton")},
        {QLatin1StringView("PhysicsAsset"), QLatin1StringView("skeleton")},
        {QLatin1StringView("AnimSequence"), QLatin1StringView("animation")},
        {QLatin1StringView("AnimMontage"), QLatin1StringView("animation")},
        {QLatin1StringView("BlendSpace"), QLatin1StringView("animation")},
        {QLatin1StringView("Texture2D"), QLatin1StringView("texture")},
        {QLatin1StringView("TextureCube"), QLatin1StringView("texture")},
        {QLatin1StringView("SoundWave"), QLatin1StringView("sound")},
        {QLatin1StringView("SoundCue"), QLatin1StringView("sound")},
        {QLatin1StringView("MetaSoundSource"), QLatin1StringView("sound")},
        {QLatin1StringView("NiagaraSystem"), QLatin1StringView("effect")},
        {QLatin1StringView("NiagaraEmitter"), QLatin1StringView("effect")},
        {QLatin1StringView("ParticleSystem"), QLatin1StringView("effect")},
        {QLatin1StringView("UserDefinedEnum"), QLatin1StringView("data")},
        {QLatin1StringView("UserDefinedStruct"), QLatin1StringView("data")},
        {QLatin1StringView("DataTable"), QLatin1StringView("data")},
        {QLatin1StringView("DataAsset"), QLatin1StringView("data")},
        {QLatin1StringView("CurveFloat"), QLatin1StringView("data")},
        {QLatin1StringView("InputAction"), QLatin1StringView("input")},
        {QLatin1StringView("InputMappingContext"), QLatin1StringView("input")},
    };
    for (const auto &[name, kind] : byClass) {
        if (assetClass == name)
            return kind;
    }
    if (assetClass.startsWith(QLatin1StringView("Sound")))
        return QStringLiteral("sound");
    if (assetClass.startsWith(QLatin1StringView("Texture")))
        return QStringLiteral("texture");
    return QStringLiteral("other");
}

QString unrealKindName(const QString &unrealKind)
{
    return L(QStringLiteral("kinds.unreal.%1").arg(unrealKind.isEmpty() ? QStringLiteral("other") : unrealKind));
}

QStringList largestWithThumbnails(const QList<std::pair<QString, qint64>> &filesWithSizes, int count)
{
    QList<std::pair<QString, qint64>> candidates;
    for (const auto &file : filesWithSizes) {
        if (mayHaveThumbnail(file.first))
            candidates.append(file);
    }
    const auto biggerFirst = [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first.compare(b.first, Qt::CaseInsensitive) < 0;
    };
    const qsizetype kept = std::min<qsizetype>(std::max(count, 0), candidates.size());
    std::partial_sort(candidates.begin(), candidates.begin() + kept, candidates.end(), biggerFirst);
    QStringList result;
    result.reserve(kept);
    for (qsizetype i = 0; i < kept; ++i)
        result.append(candidates.at(i).first);
    return result;
}

QString copyNameFor(const QString &path, const QDate &date, const std::function<bool(const QString &)> &taken)
{
    const bool thisYear = date.year() == QDate::currentDate().year();
    const QString day = QLocale().toString(date, thisYear ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    return sideCopyPath(path, L(QStringLiteral("inspector.copyLabel"), {{QStringLiteral("date"), day}}), taken);
}

ViewerKind viewerFor(const FileDiff &diff, bool renderMarkdown)
{
    using Kind = FileDiff::Kind;
    const bool deleted = diff.file.kind == ChangeKind::Deleted || (diff.afterSize < 0 && diff.beforeSize >= 0);
    switch (diff.kind) {
    case Kind::Text:
        if (renderMarkdown && isMarkdownPath(diff.file.path) && !diff.afterData.isEmpty())
            return ViewerKind::Markdown;
        if (renderMarkdown && UnityMaterials::isMaterialPath(diff.file.path) && (!diff.afterData.isEmpty() || !diff.beforeData.isEmpty()))
            return ViewerKind::Material;
        if (ShaderGraphs::isShaderGraphPath(diff.file.path) && (!diff.afterData.isEmpty() || !diff.beforeData.isEmpty())) {
            if (renderMarkdown)
                return ViewerKind::ShaderGraph;
            if (diff.hunks.isEmpty())
                return ViewerKind::TooBig; // a graph with more changed lines than the text view lists
        }
        return diff.hunks.isEmpty() ? ViewerKind::Message : ViewerKind::TextDiff;
    case Kind::Image:
        return ViewerKind::ImageCompare;
    case Kind::Video:
        return deleted ? ViewerKind::Missing : ViewerKind::Video;
    case Kind::Model:
        return deleted ? ViewerKind::Missing : ViewerKind::Model3D;
    case Kind::Audio:
        return deleted ? ViewerKind::Missing : ViewerKind::Audio;
    case Kind::Midi:
        return deleted ? ViewerKind::Missing : ViewerKind::Midi;
    case Kind::Binary:
        return deleted ? ViewerKind::Missing : ViewerKind::Binary;
    case Kind::TooLarge:
        return deleted ? ViewerKind::Missing : ViewerKind::TooBig;
    case Kind::LineEndingsOnly:
    case Kind::PermissionsOnly:
    case Kind::RenameOnly:
    case Kind::Conflicted:
    case Kind::NoChanges:
        return ViewerKind::Message;
    }
    return ViewerKind::Message;
}

} // namespace gitease::core
