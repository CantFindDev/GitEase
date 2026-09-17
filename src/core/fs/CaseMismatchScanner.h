#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

// A tracked file whose name on disk differs only in capital letters, e.g. renamed in
// Explorer/Finder from "logo.png" to "Logo.png". On case-insensitive disks Git doesn't notice.
struct CaseMismatch {
    QString trackedPath; // as Git knows it
    QString diskPath;    // as it is spelled on disk now

    bool operator==(const CaseMismatch &) const = default;
};

// Compares each tracked path with the real spelling on disk, reading each folder once.
// Paths that don't exist on disk are ignored (they show up as deleted in the status instead).
QList<CaseMismatch> findCaseMismatches(const QString &repositoryRoot, const QStringList &trackedPaths);

} // namespace gitease::core
