#pragma once

#include "core/model/FileChange.h"

#include <QList>
#include <QString>

#include <algorithm>
#include <iterator>

namespace gitease::core {

/// Whether `path` is a list of files Git leaves out (".gitignore", in any folder). GitEase keeps it
/// out of Changed files and says so in a notice instead, because it is not the person's work.
inline bool isIgnoreListPath(const QString &path)
{
    return path == QLatin1StringView(".gitignore") || path.endsWith(QLatin1StringView("/.gitignore"));
}

struct RepoStatus {
    QString versionName;        // the version being worked on (shared name); empty when detached
    QString branch;             // the local branch checked out: the personal copy, gitease/<id>/<version>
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
    QString lineUpPending;       // lining versions up, waiting for decisions: what is left (LineUpPlan::toText)
    bool replaying = false;      // syncing: putting unpublished snapshots after the online ones; waiting
                                 // for decisions. versionName is the version being replayed.
    QString remoteUrl;           // the online copy ("origin"); empty if the project isn't online
    QString sharedCommit;        // the shared history of notes, tags and settings (docs/06); empty while there is none
    QString versionTips;         // fingerprint of where every version is, here and online: moves when any of them does

    bool hasUpstream() const { return !upstream.isEmpty(); }
    bool hasOnlineCopy() const { return !remoteUrl.isEmpty(); }
    bool hasFirstSnapshot() const { return !headCommit.isEmpty(); }
    bool isVisiting() const { return detached && hasFirstSnapshot() && !replaying; }
    bool hasUnsavedChanges() const { return !files.isEmpty(); }
    /// The changed files the Changed files list shows: every one but the ignore lists.
    QList<FileChange> shownFiles() const
    {
        QList<FileChange> shown;
        shown.reserve(files.size());
        std::copy_if(files.cbegin(), files.cend(), std::back_inserter(shown), [](const FileChange &file) {
            return !isIgnoreListPath(file.path) || file.kind == ChangeKind::Conflicted;
        });
        return shown;
    }
    /// The ignore lists that were changed by hand, which the page offers to save or undo.
    QList<FileChange> ignoreListChanges() const
    {
        QList<FileChange> changed;
        std::copy_if(files.cbegin(), files.cend(), std::back_inserter(changed), [](const FileChange &file) {
            return isIgnoreListPath(file.path) && file.kind != ChangeKind::Conflicted;
        });
        return changed;
    }
    bool hasConflicts() const
    {
        return std::any_of(files.cbegin(), files.cend(),
                           [](const FileChange &file) { return file.kind == ChangeKind::Conflicted; });
    }
    // Waiting for the user to decide about files that two sides changed (or to cancel).
    bool needsDecisions() const { return merging || replaying || !pendingBringBack.isEmpty() || hasConflicts(); }
};

} // namespace gitease::core
