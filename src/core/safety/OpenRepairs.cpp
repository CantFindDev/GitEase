#include "core/safety/OpenRepairs.h"

namespace gitease::core {

bool isAutomaticPutAsideReason(const QString &reason)
{
    return reason == QLatin1StringView("switch") || reason == QLatin1StringView("visit")
           || reason == QLatin1StringView("bring-in") || reason == QLatin1StringView("line-up")
           || reason == QLatin1StringView("sync") || reason == QLatin1StringView("big-files")
           || reason == QLatin1StringView("reverse") || reason == QLatin1StringView("rewind");
}

OpenRepairs OpenRepairs::plan(const RepoStatus &status, const QList<PutAsideEntry> &kept)
{
    OpenRepairs repairs;
    // Git's own state says whether decisions are still open; GitEase's settings only name what started them.
    const bool waiting = status.merging || status.replaying;
    if (!waiting) {
        if (!status.syncVersion.isEmpty())
            repairs.staleSettings.append(QStringLiteral("syncpending"));
        if (!status.bringInVersion.isEmpty())
            repairs.staleSettings.append(QStringLiteral("bringinversion"));
        if (!status.lineUpPending.isEmpty())
            repairs.staleSettings.append(QStringLiteral("lineuppending"));
    }
    if (!status.detached && !status.replaying && !status.visitReturnVersion.isEmpty())
        repairs.staleSettings.append(QStringLiteral("visitreturn"));

    if (waiting || !status.pendingBringBack.isEmpty() || status.detached || status.hasUnsavedChanges() || !status.hasFirstSnapshot()
        || status.versionName.isEmpty())
        return repairs;
    // Which steps were cut off, by the reason they put work aside with.
    QStringList cutOff;
    if (repairs.staleSettings.contains(QStringLiteral("syncpending")))
        cutOff.append(QStringLiteral("sync"));
    if (repairs.staleSettings.contains(QStringLiteral("bringinversion")))
        cutOff.append(QStringLiteral("bring-in"));
    if (repairs.staleSettings.contains(QStringLiteral("lineuppending")))
        cutOff.append(QStringLiteral("line-up"));
    for (const PutAsideEntry &entry : kept) { // newest first, as bringing back picks
        if (entry.kind != PutAsideEntry::Kind::PutAside || entry.versionName != status.versionName || !entry.canBringBack()
            || !isAutomaticPutAsideReason(entry.reason))
            continue;
        const bool moved = entry.baseId != status.headCommit;
        if (moved && !cutOff.contains(entry.reason))
            continue;
        repairs.bringBackStrandedWork = true;
        repairs.allowMovedBase = moved;
        break;
    }
    return repairs;
}

} // namespace gitease::core
