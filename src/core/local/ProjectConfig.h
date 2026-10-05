#pragma once

#include "core/model/SnapshotTags.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace gitease::core {

/// The shared project settings in `.gitease/config.json` (docs/02), committed so the whole team
/// has them. Only GitEase writes the file; edits by hand are put back (GiteaseFolder). The central
/// lists in GitEase's own settings use the same shape.
namespace ProjectConfig {

/// Where the file lives, relative to the project root.
inline constexpr QLatin1StringView kPath{".gitease/config.json"};

/// The project's own conventions in `json`, in file order; nullopt while it never chose its own.
/// Team tags of older versions read as the defaults followed by them.
std::optional<QList<SnapshotTag>> conventions(const QByteArray &json);
/// `json` with its conventions replaced by `conventions`; every other field is kept as it was.
QByteArray withConventions(const QByteArray &json, const QList<SnapshotTag> &conventions);

/// The project's own tags in `json`, in file order; nullopt while it never chose its own.
std::optional<QList<TagDefinition>> tags(const QByteArray &json);
/// `json` with its tags replaced by `tags`; every other field is kept as it was.
QByteArray withTags(const QByteArray &json, const QList<TagDefinition> &tags);

/// The colours chosen for versions in `json`, by version name: an index into the version colours.
QHash<QString, int> versionColors(const QByteArray &json);
/// `json` with version `name`'s chosen colour set to `index`, or removed when `index` is negative.
QByteArray withVersionColor(const QByteArray &json, const QString &name, int index);

/// The id a convention or tag named `name` is written as: lower case letters, digits and
/// dashes ("Level design" → "level-design"). Empty when nothing usable is left.
QString tagIdFor(const QString &name);

} // namespace ProjectConfig

} // namespace gitease::core
