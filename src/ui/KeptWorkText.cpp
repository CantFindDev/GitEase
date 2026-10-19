#include "ui/KeptWorkText.h"
#include "core/i18n/Localization.h"

namespace gitease::ui::KeptWorkText {
QString title(const core::PutAsideEntry &entry)
{
    if (entry.foldedCount > 0) {
        if (entry.kind == core::PutAsideEntry::Kind::Backup)
            return core::L(QStringLiteral("keptWork.safetyBackups"), {{QStringLiteral("count"), entry.foldedCount + 1}});
        core::PutAsideEntry single = entry;
        single.foldedCount = 0;
        return core::L(QStringLiteral("keptWork.titleAndMore"), {{QStringLiteral("title"), title(single)}, {QStringLiteral("count"), entry.foldedCount}});
    }
    if (entry.kind == core::PutAsideEntry::Kind::Backup)
        return core::L(QStringLiteral("keptWork.safetyBackup"));
    if (entry.reason == QLatin1StringView("visit-edits"))
        return core::L(QStringLiteral("keptWork.editsMadeWhileVisitingOldSnapshot"));
    if (entry.reason == QLatin1StringView("manual"))
        return entry.versionName.isEmpty() ? core::L(QStringLiteral("keptWork.changesPutAside"))
                                           : core::L(QStringLiteral("keptWork.changesPutAsideVersion"), {{QStringLiteral("version"), entry.versionName}});
    return entry.versionName.isEmpty() ? core::L(QStringLiteral("keptWork.unsavedWork")) : core::L(QStringLiteral("keptWork.unsavedWorkVersion"), {{QStringLiteral("version"), entry.versionName}});
}

QString reason(const core::PutAsideEntry &entry)
{
    const QString &key = entry.reason;
    if (key == QLatin1StringView("switch"))
        return core::L(QStringLiteral("keptWork.keptWhenSwitchedVersions"));
    if (key == QLatin1StringView("visit"))
        return core::L(QStringLiteral("keptWork.keptWhenVisitedOldSnapshot"));
    if (key == QLatin1StringView("visit-edits"))
        return core::L(QStringLiteral("keptWork.keptWhenReturnedLatestSnapshot"));
    if (key == QLatin1StringView("bring-in"))
        return core::L(QStringLiteral("keptWork.keptWhileBringingAnotherVersion"));
    if (key == QLatin1StringView("line-up"))
        return core::L(QStringLiteral("keptWork.keptWhileLiningUpVersions"));
    if (key == QLatin1StringView("bring-back"))
        return core::L(QStringLiteral("keptWork.keptWhileBringingOtherWorkBack"));
    if (key == QLatin1StringView("manual"))
        return core::L(QStringLiteral("keptWork.putAsideBy"));
    if (key == QLatin1StringView("discard"))
        return core::L(QStringLiteral("keptWork.takenBeforeDiscardingChanges"));
    if (key == QLatin1StringView("restore"))
        return core::L(QStringLiteral("keptWork.takenBeforeRestoringFile"));
    if (key == QLatin1StringView("action"))
        return core::L(QStringLiteral("keptWork.takenBeforeRunningAction"));
    if (key == QLatin1StringView("console"))
        return core::L(QStringLiteral("keptWork.takenBeforeRunningGitCommand"));
    if (key == QLatin1StringView("sync"))
        return core::L(QStringLiteral("keptWork.keptWhileSyncing"));
    if (key == QLatin1StringView("repair"))
        return core::L(QStringLiteral("keptWork.takenBeforeRepairingNotes"));
    if (key == QLatin1StringView("big-files"))
        return core::L(QStringLiteral("keptWork.keptWhileBigFilesMovedOwn"));
    if (key == QLatin1StringView("reverse"))
        return core::L(QStringLiteral("keptWork.keptWhileUndoingSnapshot"));
    if (key == QLatin1StringView("rewound"))
        return core::L(QStringLiteral("keptWork.snapshotsTakenOffByRewind"));
    if (key == QLatin1StringView("rewind"))
        return core::L(QStringLiteral("keptWork.keptWhenVersionRewound"));
    if (key.startsWith(QLatin1StringView("cancel")))
        return core::L(QStringLiteral("keptWork.takenBeforeGoingBack"));
    return entry.kind == core::PutAsideEntry::Kind::Backup ? core::L(QStringLiteral("keptWork.takenBeforeChange")) : core::L(QStringLiteral("keptWork.keptByGitease"));
}

} // namespace gitease::ui::KeptWorkText
