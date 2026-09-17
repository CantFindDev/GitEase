#include "core/model/FileLock.h"

#include <algorithm>

namespace gitease::core {

const FileLock *lockFor(const QList<FileLock> &locks, const QString &path)
{
    const auto it = std::find_if(locks.cbegin(), locks.cend(),
                                 [&path](const FileLock &lock) { return lock.path == path; });
    return it == locks.cend() ? nullptr : &*it;
}

QStringList lockedByOthers(const QList<FileChange> &files, const QList<FileLock> &locks)
{
    QStringList blocked;
    for (const FileChange &file : files) {
        // A rename moves the work away from the name the lock was taken on, so both count.
        for (const QString &path : {file.path, file.originalPath}) {
            if (path.isEmpty() || blocked.contains(path))
                continue;
            const FileLock *lock = lockFor(locks, path);
            if (lock && !lock->mine)
                blocked.append(path);
        }
    }
    return blocked;
}

} // namespace gitease::core
