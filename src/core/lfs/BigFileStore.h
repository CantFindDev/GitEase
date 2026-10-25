#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// How much room the big-file store of a project takes, and how much of it clearing would give back.
struct BigFileSpace {
    bool available = false;   ///< false when the project isn't online: nothing can be cleared then
    qint64 totalBytes = 0;    ///< every big file kept on this computer
    qint64 clearableBytes = 0;
    int clearableFiles = 0;
    int keptForWork = 0;      ///< older files kept because put-aside work, a backup or an unsent snapshot uses them
    qint64 clearedBytes = 0;  ///< what this run gave back (0 when it only measured)
    QDateTime lastCleared;    ///< invalid when never
};

/// What clearing would remove.
struct StoreClearPlan {
    QStringList remove; ///< big-file ids
    int kept = 0;       ///< older uploaded files kept because GitEase's own work (put aside, unsent) uses them
    qint64 bytes = 0;

    bool isEmpty() const { return remove.isEmpty(); }
};

/// Clearing older big files out of a project's big-file store (docs/17 TA-2). GitEase works the plan out
/// from git itself rather than from `git lfs prune`, whose list of what it would remove is not
/// complete: a file may go only when the online history names it (so the server has it), no version's
/// newest snapshot, the saving list or any snapshot of the last days uses it, and nothing that exists
/// only here (unsent snapshots, put-aside work, backups) holds it. Pure: no git, no files, no widgets.
class BigFileStore {
public:
    /// How many days of snapshots keep their big files, unless Settings say otherwise.
    static constexpr int kDefaultKeepDays = 14;
    /// How often the automatic clearing runs.
    static constexpr int kEveryDays = 7;

    /// The blob ids in `git ls-files --stage -z` output.
    static QStringList indexBlobs(const QByteArray &lsFiles);

    /// The snapshots whose files must stay, from `git rev-list --parents` output of the snapshots
    /// since the cut-off: each of them and its parents (how the files were just before it changed them).
    static QStringList windowCommits(const QByteArray &revListParents);

    /// The ids in output with one id at the start of each line (`git rev-list`, `for-each-ref`).
    static QStringList ids(const QByteArray &lines);

    /// What to remove: what is stored (`sizes`, the files really on disk) that the online history
    /// names (`uploaded`), minus `keep` (recent snapshots, newest snapshots, the saving list) and
    /// `ownWork` (only here). Counting `ownWork` separately says why a file stayed.
    static StoreClearPlan plan(const QHash<QString, qint64> &sizes, const QSet<QString> &uploaded,
                               const QSet<QString> &keep, const QSet<QString> &ownWork);

    /// True when automatic clearing should run: switched on, and never run or last run at least
    /// kEveryDays ago (or in the future, a clock that was wrong).
    static bool isDue(bool enabled, const QDateTime &last, const QDateTime &now);
};

} // namespace gitease::core
