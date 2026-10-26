#pragma once

#include "core/model/SnapshotTags.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// The shared project settings in `.gitease/config.json` (docs/02), committed so the whole team
/// has them. Only GitEase writes the file; edits by hand are put back (GiteaseFolder). The central
/// lists in GitEase's own settings use the same shape.
namespace ProjectConfig {

/// Where the file lives, relative to the project root.
inline constexpr QLatin1StringView kPath{".gitease/config.json"};

/// Two changes of the settings in `base` put together: a field only one side changed takes that
/// side's value, objects (version colours, the look) are put together field by field the same way,
/// and a field both sides changed differently keeps `ours`.
QByteArray merged(const QByteArray &base, const QByteArray &ours, const QByteArray &theirs);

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

/// The file or folder the team chose to open the project in its program ("Open in…",
/// core/launch/ProjectEditors), relative to the project root; "" is the project folder itself.
/// Nullopt while nobody chose one, and the main one found is used.
std::optional<QString> mainFile(const QByteArray &json);
/// `json` with the chosen main file set to `path`, or removed for nullopt; every other field is kept.
QByteArray withMainFile(const QByteArray &json, const std::optional<QString> &path);

/// How GitEase reserves files by itself when someone changes them (docs/17 TA-3). Shared with the
/// team, so everyone works the same way.
struct AutoReserve {
    bool enabled = true;          ///< on unless the team turned it off
    bool textKinds = false;       ///< also the text files that can't be put together line by line
    QStringList offVersions;      ///< versions where it is off, as patterns ("release/*")
    QStringList skippedFolders;   ///< folders it leaves alone, relative to the root, '/' separators

    bool operator==(const AutoReserve &) const = default;
};

/// The project's automatic reserving in `json`; the defaults when it never chose.
AutoReserve autoReserve(const QByteArray &json);
/// `json` with automatic reserving set to `settings`; every other field is kept.
QByteArray withAutoReserve(const QByteArray &json, const AutoReserve &settings);

/// How GitEase warns about files changed lately in other versions (docs/17 TA-5). Shared with the
/// team, so everyone is warned the same way.
struct OtherVersions {
    bool enabled = true;          ///< on unless the team turned it off
    int days = 7;                 ///< how many days back a change still counts
    QStringList skippedVersions;  ///< versions never looked at, as patterns ("release/*")

    bool operator==(const OtherVersions &) const = default;
};

/// The longest look back the settings take, in days.
inline constexpr int kOtherVersionsMaxDays = 90;

/// The project's other-version warnings in `json`; the defaults when it never chose.
OtherVersions otherVersions(const QByteArray &json);
/// `json` with the other-version warnings set to `settings`; every other field is kept.
QByteArray withOtherVersions(const QByteArray &json, const OtherVersions &settings);

/// Where a project's own picture is kept, relative to the project root.
inline constexpr QLatin1StringView kPicturePath{".gitease/project-picture.png"};
/// The icon name that means "the project's own picture" rather than a registry icon.
inline constexpr QLatin1StringView kPictureIcon{"@picture"};
/// The icon name that means "the name's first letters on the colour"; no icon at all is the
/// project's own capybara.
inline constexpr QLatin1StringView kLettersIcon{"@letters"};

/// What the team calls the project and how it is drawn in tabs and lists.
struct ProjectLook {
    QString name;        ///< empty: the folder's name
    QString icon;        ///< a registry icon name, kPictureIcon or kLettersIcon; empty: its own capybara
    int colorIndex = -1; ///< into the avatar colours; negative: picked from the name

    bool operator==(const ProjectLook &) const = default;
};

/// The project's name, icon and colour in `json`; every field empty when it never chose them.
ProjectLook look(const QByteArray &json);
/// `json` with the project's look set to `look`; empty fields are left out of the file.
QByteArray withLook(const QByteArray &json, const ProjectLook &look);
/// The look actually shown for a project in `folderName` that chose `chosen`: the folder name and
/// a colour from the name fill whatever it left empty.
ProjectLook shownLook(const ProjectLook &chosen, const QString &folderName, int colorCount);
/// The one or two letters drawn for `name` when it has no icon ("Game Demo" → "GD", "unreality" → "UN").
QString initialsOf(const QString &name);

/// The id a convention or tag named `name` is written as: lower case letters, digits and
/// dashes ("Level design" → "level-design"). Empty when nothing usable is left.
QString tagIdFor(const QString &name);
/// The word a convention typed as `name` is written as in titles: its letters as typed, capitals
/// and underscores kept, anything else a dash ("BREAKING CHANGE" → "BREAKING-CHANGE"). Empty when
/// nothing usable is left.
QString conventionWordFor(const QString &name);

} // namespace ProjectConfig

} // namespace gitease::core
