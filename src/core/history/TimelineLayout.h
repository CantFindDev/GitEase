#pragma once

#include "core/model/Timeline.h"

#include <QHash>
#include <QSet>
#include <QStringList>

namespace gitease::core {

inline constexpr int kTimelineColorCount = 8;
inline constexpr int kTimelineGoneColor = kTimelineColorCount - 1; // gray: a version that no longer exists

// A color for every version that stays the same whichever version is current: main/master is always
// color 0 (blue); the others get a color from their name, and different versions get different colors
// while there are enough. Red is never used: it's reserved for kept work.
/// A colour chosen for a version by hand (setChosenVersionColors) wins over the one from its name.
QHash<QString, int> versionColors(const QStringList &names);

/// The colours the project at `root` chose for its versions (.gitease/config.json), by version name,
/// each a colour index below kTimelineGoneColor; an empty map forgets the project.
void setChosenVersionColors(const QString &root, const QHash<QString, int> &chosen);

// Arranges snapshots into one lane (column) per version, so lines never cross:
//  - each version claims its own snapshots by walking back along its first parents;
//    main/master goes first, then the current version, then the most recently changed;
//  - the current version is always the leftmost column;
//  - where a version begins inside another one, a "Started" arrow points out of that lane;
//  - snapshots that bring another version in are hidden; a "BroughtIn" arrow points from the
//    snapshot that came in to the lane it came into;
//  - snapshots of versions that no longer exist get a lane named after the merge that brought them
//    in (e.g. "Merge branch 'cover-ideas'");
//  - kept work (put aside / backups) appears as extra rows above the snapshot it was based on;
//  - lanes that never overlap in time may share a column;
//  - snapshots only online (`onlineTips` are origin's versions) continue their version's lane when
//    the online copy is simply ahead, or start a lane of their own in its colour when it went
//    another way; those in `notGotYet` are marked so All versions draws them dashed and faded.
// `snapshots` must be newest first with children before parents (git log --date-order).
Timeline buildTimeline(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                       const QString &currentVersion, const QSet<QString> &notUploaded,
                       const QList<PutAsideEntry> &kept = {}, const QString &headId = {},
                       const QList<VersionTip> &onlineTips = {}, const QSet<QString> &notGotYet = {});

// The history of the version you're on as one straight line in that version's color: every snapshot
// in `inHistory` (all snapshots the project folder is built from, including ones brought in), merges
// hidden, no arrows. Snapshots made in another version say where they came from (`cameFrom`).
// `snapshots` and `versions` are the same as for buildTimeline() over all versions, so names match.
Timeline buildVersionHistory(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                             const QString &currentVersion, const QSet<QString> &notUploaded,
                             const QList<PutAsideEntry> &kept, const QString &headId,
                             const QSet<QString> &inHistory);

} // namespace gitease::core
