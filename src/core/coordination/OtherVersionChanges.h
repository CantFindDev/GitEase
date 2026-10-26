#pragma once

#include "core/local/ProjectConfig.h"
#include "core/model/FileChange.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>

namespace gitease::core {

/// A file changed lately in another version than the one being worked on (docs/17 TA-5): changing
/// it here too will likely clash when the two versions meet.
struct OtherVersionChange {
    QString path;
    QString version;  ///< the other version's name
    QString person;   ///< who changed it there most recently
    QDateTime when;   ///< when they did
    int colorIndex = 0; ///< the other version's colour (versionColors)
    bool online = false; ///< found in the version's online copy, not (only) in this computer's

    bool operator==(const OtherVersionChange &) const = default;
};

/// Finding the files other versions changed lately. Pure: no git, no files, no widgets.
namespace OtherVersionChanges {

/// The file kept in RepositoryState::localFolder() naming the warnings dismissed, per file and version.
inline constexpr QLatin1StringView kDismissedFile{"otherversions-dismissed.json"};

/// One place a version's snapshots can be read from: its copy on this computer or online.
struct Source {
    QString version;  ///< the version's name
    QString ref;      ///< the full ref to read ("refs/heads/…", "refs/remotes/origin/…")
    QDateTime tipTime; ///< when its newest snapshot was made

    bool operator==(const Source &) const = default;
};

/// The sources among `candidates` worth reading: not `current` (its own online copy has the online
/// clash warning), not a version the settings skip, and with a snapshot within the days looked back
/// from `now`. Nothing while the settings are off.
QList<Source> toLookAt(const QList<Source> &candidates, const QString &current, const ProjectConfig::OtherVersions &settings,
                       const QDateTime &now);

/// The changes in the output of `git log -z --name-only --no-renames --format=%x01%aN%x00%at` read
/// from `version`, newest first, one per file (its newest change). Note files are left out.
QList<OtherVersionChange> parseLog(const QByteArray &output, const QString &version);

/// `changes` with one entry per file and version, the newest (the online copy's when both are as
/// new); sorted by path, then newest first.
QList<OtherVersionChange> merged(const QList<OtherVersionChange> &changes);

/// The changes in `changes` about files changed, unsaved, in `files` (a renamed file under either
/// name), that were not dismissed (`dismissed` holds dismissKey()s). In the order of `changes`.
QList<OtherVersionChange> toWarn(const QList<OtherVersionChange> &changes, const QList<FileChange> &files,
                                 const QSet<QString> &dismissed);

/// "Changed in ending-b by Ada, 2 days ago" for `change`, its time told against `now`.
QString describe(const OtherVersionChange &change, const QDateTime &now);
/// How long before `now` `when` was, in words: "just now", "5 min ago", "3 h ago", "2 days ago".
QString howLongAgo(const QDateTime &when, const QDateTime &now);

/// The key a dismissed warning is remembered by: its version and file.
QString dismissKey(const QString &version, const QString &path);

/// The dismissed keys in the record file's contents; nothing for a missing or broken file.
QSet<QString> readDismissed(const QByteArray &json);
/// The record file's contents for `keys`.
QByteArray dismissedRecord(const QSet<QString> &keys);

} // namespace OtherVersionChanges

} // namespace gitease::core
