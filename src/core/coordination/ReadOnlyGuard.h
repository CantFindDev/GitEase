#pragma once

#include "core/model/FileLock.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace gitease::core {

/// Keeping a file someone else reserved read-only on this computer, so no program saves over it,
/// and writable again once it is given back (docs/17 TA-4). Works for any reserved file, big or not.
namespace ReadOnlyGuard {

/// The file kept in RepositoryState::localFolder() naming the files GitEase made read-only.
inline constexpr QLatin1StringView kRecordFile{"readonly.json"};

/// A file GitEase took the right to write away from, with the permissions it had before
/// (QFileDevice::Permissions as an int).
struct Marked {
    QString path;        ///< repo-relative, '/' separators
    int permissions = 0;

    bool operator==(const Marked &) const = default;
};

/// What the disk says about one file right now.
struct OnDisk {
    bool exists = false;
    bool writable = false;
};

/// What to change: files to make read-only, marked files to make writable again, and the marked
/// files that stay as they are.
struct Plan {
    QStringList protect;
    QList<Marked> release;
    QList<Marked> keep;

    bool isEmpty() const { return protect.isEmpty() && release.isEmpty(); }
};

/// The paths in `locks` held by someone other than this person.
QStringList othersReserved(const QList<FileLock> &locks);

/// Plans the changes for `reserved` (the paths others hold now) against `marked` (the record),
/// asking `look` about each file. A writable file someone else holds is protected; one already
/// read-only that GitEase didn't mark is left alone and never made writable later. A marked file
/// nobody else holds any more is released when still read-only. Missing files are forgotten.
Plan plan(const QStringList &reserved, const QList<Marked> &marked, const std::function<OnDisk(const QString &)> &look);

/// Applies the plan for `locks` to the project at `root`, keeping the record in `localFolder`.
/// With `protecting` false (the project is not online, or was closed for good) every marked file
/// is released. Returns the paths whose permissions it changed.
QStringList apply(const QString &root, const QString &localFolder, const QList<FileLock> &locks, bool protecting);

/// The marked files in the record file's contents; nothing for a missing or broken file.
QList<Marked> readRecord(const QByteArray &json);
/// The record file's contents for `marked`.
QByteArray record(const QList<Marked> &marked);

} // namespace ReadOnlyGuard

} // namespace gitease::core
