#pragma once

#include "core/model/FileDiff.h"

#include <QDate>
#include <QString>

#include <functional>

namespace gitease::core {

/// What a file is, from its name alone: decides its icon, its kind name and which previews apply.
enum class FileCategory { Picture, Video, Model, Audio, Text, Code, Archive, Other };

/// The category of `path` from its ending, case-insensitively; Other when the ending is unknown.
FileCategory categoryFor(const QString &path);

/// The lower-case ending of `path` without the dot, or empty for a name without one (and for a
/// dotfile such as ".gitattributes").
QString fileEnding(const QString &path);

/// The kind of file in plain words ("Photoshop document", "PNG picture"): a name of its own for
/// the formats people know by name, otherwise the ending and the category.
QString kindName(const QString &path);

/// The `count` biggest files that can have a thumbnail (pictures, videos, 3D models), biggest
/// first, from paths paired with their sizes in bytes; for a folder's grid (docs/ui/06 §8).
QStringList largestWithThumbnails(const QList<std::pair<QString, qint64>> &filesWithSizes, int count);

/// Whether `path` is an Unreal Engine package (.uasset or .umap).
bool isUnrealAsset(const QString &path);

/// Whether a file like `path` can have a picture of its own: pictures, videos, 3D models and
/// Unreal packages (which carry the editor's thumbnail).
bool mayHaveThumbnail(const QString &path);

/// The kind of Unreal asset a class name ("World", "StaticMesh") stands for: level, blueprint,
/// material, mesh, skeleton, animation, texture, sound, effect, interface, data, input or other.
QString unrealKindOf(const QString &assetClass);

/// The kind name of an Unreal asset of kind `unrealKind` (from unrealKindOf), e.g. "Unreal level".
QString unrealKindName(const QString &unrealKind);

/// Which viewer the Inspector shows for one loaded file (docs/ui/06 §3).
enum class ViewerKind {
    ImageCompare, ///< two pictures compared three ways
    Markdown,     ///< the page rendered
    TextDiff,     ///< lines added and removed
    Model3D,
    Material,     ///< a Unity material on a ball, before and now
    ShaderGraph,  ///< a Unity Shader Graph drawn as its graph, before, now and the changes
    Video,
    Audio,        ///< waveforms before and now, played one side at a time
    Midi,         ///< piano rolls before and now
    Binary,       ///< a card: the kind, the sizes and how to open it
    TooBig,       ///< the same card, saying it is too big to preview
    Missing,      ///< the file was deleted and there is nothing worth drawing of it
    Message,      ///< a sentence: only line endings changed, a conflict, nothing to show, …
};

/// The viewer for `diff`; `renderMarkdown` is the person's choice for this kind of file. Pictures
/// and text keep their own viewer when deleted, because the removed content is worth seeing.
ViewerKind viewerFor(const FileDiff &diff, bool renderMarkdown);

/// A free name beside `path` for its version from `date`: "belly (from 3 Sep).blend", then
/// "(from 3 Sep 2)", … `taken` answers whether a repository-relative path is already used.
QString copyNameFor(const QString &path, const QDate &date, const std::function<bool(const QString &)> &taken);

} // namespace gitease::core
