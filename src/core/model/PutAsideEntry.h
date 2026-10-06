#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

namespace gitease::core {

// Work GitEase kept safe: unsaved changes put aside (e.g. when switching versions) or a safety backup
// taken before a risky action. Both can be brought back.
struct PutAsideEntry {
    enum class Kind {
        PutAside, // the project folder was cleaned afterwards; shown red on the timeline
        Backup,   // the project folder was left as it was (taken before discard, restore, ...)
    };

    Kind kind = Kind::PutAside;
    QString ref;         // refs/gitease/aside/... or refs/gitease/backup/...
    QString id;          // commit holding the kept files
    QString baseId;      // snapshot the work was based on; empty if it can't be brought back
    QDateTime when;
    QString reason;      // "switch", "visit", "bring-in", "manual", "discard", "restore", "bring-back", ...
    QString versionName; // version it belonged to; empty while visiting an old snapshot
    int foldedCount = 0; // older entries of the same kind on the same snapshot, shown folded under this one

    bool canBringBack() const { return !baseId.isEmpty(); }
    bool operator==(const PutAsideEntry &) const = default;
};

// A version (branch) as shown in the versions menu.
struct VersionInfo {
    QString name;
    QString tipId;
    QString upstream;         // e.g. "origin/main"; empty if never shared
    bool isCurrent = false;
    bool isMergedIntoCurrent = false; // everything in it is already in the current version
    int notInCurrent = 0;             // its snapshots that the current version doesn't have yet
    bool onlyOnline = false;          // on the server only: someone else made it; switching makes this computer's copy

    bool operator==(const VersionInfo &) const = default;
};

} // namespace gitease::core
