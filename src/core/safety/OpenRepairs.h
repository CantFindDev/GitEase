#pragma once

#include "core/model/PutAsideEntry.h"
#include "core/model/RepoStatus.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// Whether work put aside for `reason` is given back by GitEase itself once the step that took it is done
/// (a switch, a visit, a sync...), rather than by the person from Put aside.
bool isAutomaticPutAsideReason(const QString &reason);

/// What opening a project puts right after GitEase was stopped half-way (a crash, a forced quit).
struct OpenRepairs {
    /// gitease.* settings that say GitEase is in the middle of something git is no longer in.
    QStringList staleSettings;
    /// Work GitEase put aside for this version and never gave back, with the folder clean and the version
    /// where it was taken from: it is brought back.
    bool bringBackStrandedWork = false;
    /// The stranded work comes from a sync, bring-in or line-up that was cut off, which may have moved the
    /// version on: it comes back onto the newer snapshot too.
    bool allowMovedBase = false;

    bool isEmpty() const { return staleSettings.isEmpty() && !bringBackStrandedWork; }

    /// Decides from the project's status and its kept work. Never touches work the person put aside.
    static OpenRepairs plan(const RepoStatus &status, const QList<PutAsideEntry> &kept);
};

} // namespace gitease::core
