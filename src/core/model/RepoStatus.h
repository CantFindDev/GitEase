#pragma once

#include "core/model/FileChange.h"

#include <QList>
#include <QString>

#include <algorithm>

namespace gitease::core {

struct RepoStatus {
    QString versionName;        // current branch; empty when detached
    QString headCommit;         // empty before the first snapshot
    bool detached = false;
    QString upstream;           // e.g. "origin/main"; empty if never synced
    int aheadCount = 0;         // "yours to upload"
    int behindCount = 0;        // "new changes from others" (as of the last fetch)
    QList<FileChange> files;

    // What GitEase is in the middle of (kept in the repository's local git config as gitease.*).
    bool merging = false;        // bringing another version in; waiting for decisions on some files
    QString bringInVersion;      // the version being brought in, if GitEase started it
    QString visitReturnVersion;  // visiting an old snapshot: the version "Return to latest" goes back to
    QString pendingBringBack;    // bringing back put-aside work that clashed: the entry's ref
    QString syncVersion;         // a sync of this version is in progress (waiting for decisions)
    bool replaying = false;      // syncing: putting unpublished snapshots after the online ones; waiting
                                 // for decisions. versionName is the version being replayed.
    QString remoteUrl;           // the online copy ("origin"); empty if the project isn't online

    bool hasUpstream() const { return !upstream.isEmpty(); }
    bool hasOnlineCopy() const { return !remoteUrl.isEmpty(); }
    bool hasFirstSnapshot() const { return !headCommit.isEmpty(); }
    bool isVisiting() const { return detached && hasFirstSnapshot() && !replaying; }
    bool hasUnsavedChanges() const { return !files.isEmpty(); }
    bool hasConflicts() const
    {
        return std::any_of(files.cbegin(), files.cend(),
                           [](const FileChange &file) { return file.kind == ChangeKind::Conflicted; });
    }
    // Waiting for the user to decide about files that two sides changed (or to cancel).
    bool needsDecisions() const { return merging || replaying || !pendingBringBack.isEmpty() || hasConflicts(); }
};

} // namespace gitease::core
