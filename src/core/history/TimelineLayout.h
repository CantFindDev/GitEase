#pragma once

#include "core/model/Timeline.h"

#include <QSet>

namespace gitease::core {

inline constexpr int kTimelineColorCount = 8;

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
//  - lanes that never overlap in time may share a column.
// `snapshots` must be newest first with children before parents (git log --date-order).
Timeline buildTimeline(const QList<Snapshot> &snapshots, const QList<VersionTip> &versions,
                       const QString &currentVersion, const QSet<QString> &notUploaded,
                       const QList<PutAsideEntry> &kept = {}, const QString &headId = {});

} // namespace gitease::core
