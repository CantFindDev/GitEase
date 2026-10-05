#pragma once

#include "core/model/PutAsideEntry.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// How many safety copies a project keeps, and how much space they may take (docs/05).
struct BackupLimits {
    static constexpr int kMinKeep = 1;
    static constexpr int kMaxKeep = 50;
    static constexpr qint64 kDefaultMaxBytes = qint64(2) * 1024 * 1024 * 1024;

    int keep = 5;
    qint64 maxBytes = kDefaultMaxBytes; ///< 0 means no size limit

    bool operator==(const BackupLimits &) const = default;
};

/// What the safety copies of one project hold beyond the snapshots they were taken from.
struct BackupUsage {
    int count = 0;
    qint64 bytes = 0; ///< on disk, compressed; a file held by several copies counts once

    bool operator==(const BackupUsage &) const = default;
};

/// One safety copy and the bytes it holds that no newer safety copy also holds.
struct BackupSize {
    PutAsideEntry entry;
    qint64 bytes = 0;
};

/// Deciding which safety copies to forget. Put-aside work is never part of it; only entries of
/// kind Backup are.
namespace BackupRetention {

/// The safety copies among `entries`, newest first (by ref name, which carries the time to the millisecond).
QList<PutAsideEntry> backupsNewestFirst(const QList<PutAsideEntry> &entries);

/// Lines for `git diff-tree --stdin`: each copy against the snapshot it was taken from, or alone when it has none.
QByteArray diffTreeInput(const QList<PutAsideEntry> &backups);

/// Reads `git diff-tree --stdin -r -z --root --no-renames` output: the files each copy holds, by object id.
QHash<QString, QStringList> parseHeldObjects(const QByteArray &output);

/// Reads `git cat-file --batch-check="%(objectname) %(objectsize:disk)"`; missing objects are left out.
QHash<QString, qint64> parseObjectSizes(const QByteArray &output);

/// Gives each copy (newest first) the size of the objects it holds that no newer copy holds, so the
/// sizes of the newest N copies add up to what those N copies take together.
QList<BackupSize> attributeSizes(const QList<PutAsideEntry> &backupsNewestFirst,
                                 const QHash<QString, QStringList> &heldObjects,
                                 const QHash<QString, qint64> &objectSizes);

/// The count and combined size of `sizes`.
BackupUsage usage(const QList<BackupSize> &sizes);

/// The copies to forget: the oldest beyond `limits.keep`, then older ones while the rest is over
/// `limits.maxBytes`. The newest copy, the one just taken, is always kept.
QList<PutAsideEntry> toForget(const QList<BackupSize> &newestFirst, const BackupLimits &limits);

} // namespace BackupRetention
} // namespace gitease::core
