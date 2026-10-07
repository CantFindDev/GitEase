#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// Notes, snapshot tags and the project's settings (docs/06, docs/02) live on a history of their own,
/// `refs/gitease/shared/main`, never in a version: changing one makes no snapshot, so nothing shows in
/// the timeline or on the server's list of commits. Sync and the background check share it, like the
/// presence records. Its tree is laid out like `.gitease/` was: notes/<userId>/<id>.json,
/// config.json, project-picture.png, tags/<userId>.<ext>. Projects from before keep their old
/// `.gitease/` files in their snapshots; GitEase reads both, the shared copy first.
namespace SharedRecords {

/// The shared history on this computer and online. It sits in a folder of its own so a fetch line
/// with a pattern brings it (an exact one would break every fetch while the server has none).
inline constexpr QLatin1StringView kRef{"refs/gitease/shared/main"};

/// Where fetching keeps this computer's copy of server `remote`'s shared history.
QString onlineCopy(const QString &remote);

/// ".gitease/notes/a/b.json" → "notes/a/b.json"; empty when `projectPath` is not inside `.gitease/`.
QString sharedPathOf(const QString &projectPath);
/// "notes/a/b.json" → ".gitease/notes/a/b.json", the name notes and settings are known by elsewhere.
QString projectPathOf(const QString &sharedPath);

/// Blob ids by path in `git ls-tree -r -z` output; anything but a blob is left out.
QHash<QString, QString> parseTree(const QByteArray &output);
/// `tree` as input for `git update-index -z --index-info`, in path order.
QByteArray indexInfo(const QHash<QString, QString> &tree);

/// Two shared histories put together file by file.
struct MergePlan {
    QHash<QString, QString> tree; ///< the merged tree; paths changed on both sides hold our blob
    QStringList bothChanged;      ///< changed differently on both sides since `base`, in path order
};
/// What `ours` and `theirs` become together: a side's change wins over an unchanged file, a file
/// removed on one side and unchanged on the other goes. Paths both sides changed differently are
/// listed for the caller to combine (note files and config.json), keeping ours meanwhile.
MergePlan planMerge(const QHash<QString, QString> &base, const QHash<QString, QString> &ours,
                    const QHash<QString, QString> &theirs);

/// Whether `sharedPath` is a settings file kept as a plain copy in the local folder (everything but notes).
bool isMirrored(const QString &sharedPath);
/// The folder in the local folder (`<git dir>/gitease/`) holding those copies; it exists only once
/// the project has a shared history, and from then on it is the only place settings are read from.
QString mirrorFolder(const QString &localFolder);
/// Where to read the shared settings file `name` ("config.json", "project-picture.png", "tags")
/// of the project at `root`: the local copy when there is a shared history, else `.gitease/<name>`.
QString settingsFile(const QString &root, const QString &name);

/// Where file notes wait for the next save of their file (docs/06), in the local folder.
QString heldFolder(const QString &localFolder);
/// Where the waiting note known as `notePath` (".gitease/notes/<userId>/<id>.json") is kept.
QString heldFile(const QString &localFolder, const QString &notePath);
/// Where the waiting note `notePath` actually is: in the local folder, or in the project folder of
/// `root` when an older GitEase left it there.
QString heldLocation(const QString &root, const QString &localFolder, const QString &notePath);

} // namespace SharedRecords

} // namespace gitease::core
