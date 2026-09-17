#pragma once

#include "core/model/FileChange.h"

#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QString>

namespace gitease::core {

// One file somebody reserved so that two people can't paint over each other's work.
// Only projects that store big files with Git LFS can have these.
struct FileLock {
    QString id;        // the lock's id on the server, needed to unlock it
    QString path;      // repo-relative, '/' separators
    QString owner;     // the name the server knows that person by
    QDateTime lockedAt;
    bool mine = false; // locked by the person using GitEase right now

    bool operator==(const FileLock &) const = default;
};

// The lock on `path`, or nullptr when the file isn't locked.
const FileLock *lockFor(const QList<FileLock> &locks, const QString &path);

// Paths among `files` that somebody else holds: work on these can't be uploaded, so GitEase
// stops before saving or syncing instead of letting the upload be refused later.
QStringList lockedByOthers(const QList<FileChange> &files, const QList<FileLock> &locks);

} // namespace gitease::core

Q_DECLARE_METATYPE(gitease::core::FileLock)
