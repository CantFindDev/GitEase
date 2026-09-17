#pragma once

#include "core/model/RepoStatus.h"

namespace gitease::core {

// What the one smart sync button offers right now. Pure, so every state is easy to test.
struct SyncAdvice {
    enum class Action {
        None,            // nothing to offer (no snapshot yet)
        PublishProject,  // not online at all: "Publish to GitHub…"
        PublishVersion,  // online, but this version isn't: "Publish this version"
        Upload,          // only yours: "Publish N snapshots"
        Download,        // only theirs: "Get N new changes"
        Both,            // "Sync: get N, publish M"
        UpToDate,        // "Up to date" (clicking still checks for news)
    };

    enum class Blocker {
        None,
        NoSnapshot,  // save a first snapshot first
        Visiting,    // looking at an old snapshot
        Deciding,    // files wait for decisions
    };

    Action action = Action::None;
    Blocker blocker = Blocker::None;
    int toUpload = 0;
    int toDownload = 0;

    bool enabled() const { return action != Action::None && blocker == Blocker::None; }
};

inline SyncAdvice adviseSync(const RepoStatus &status)
{
    SyncAdvice advice;
    if (!status.hasFirstSnapshot()) {
        advice.blocker = SyncAdvice::Blocker::NoSnapshot;
        return advice;
    }
    if (status.needsDecisions())
        advice.blocker = SyncAdvice::Blocker::Deciding;
    else if (status.isVisiting())
        advice.blocker = SyncAdvice::Blocker::Visiting;

    advice.toUpload = status.aheadCount;
    advice.toDownload = status.behindCount;
    if (!status.hasOnlineCopy())
        advice.action = SyncAdvice::Action::PublishProject;
    else if (!status.hasUpstream())
        advice.action = SyncAdvice::Action::PublishVersion;
    else if (status.aheadCount > 0 && status.behindCount > 0)
        advice.action = SyncAdvice::Action::Both;
    else if (status.aheadCount > 0)
        advice.action = SyncAdvice::Action::Upload;
    else if (status.behindCount > 0)
        advice.action = SyncAdvice::Action::Download;
    else
        advice.action = SyncAdvice::Action::UpToDate;
    return advice;
}

} // namespace gitease::core
