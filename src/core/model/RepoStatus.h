#pragma once

#include "core/model/FileChange.h"

#include <QList>
#include <QString>

namespace gitease::core {

struct RepoStatus {
    QString versionName;        // current branch; empty when detached
    QString headCommit;         // empty before the first snapshot
    bool detached = false;
    QString upstream;           // e.g. "origin/main"; empty if never synced
    int aheadCount = 0;         // "yours to upload"
    int behindCount = 0;        // "new changes from others" (as of the last fetch)
    QList<FileChange> files;

    bool hasUpstream() const { return !upstream.isEmpty(); }
    bool hasFirstSnapshot() const { return !headCommit.isEmpty(); }
};

} // namespace gitease::core
