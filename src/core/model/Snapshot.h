#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

namespace gitease::core {

// One saved snapshot (a commit).
struct Snapshot {
    QString id;               // full commit hash
    QStringList parents;      // first parent = the version it continued; more = versions brought in
    QString authorName;
    QString authorEmail;
    QDateTime when;           // author time
    QString subject;          // first line of the description
    QString description;      // the whole description

    bool isMerge() const { return parents.size() > 1; }
    QString shortId() const { return id.left(7); }
    bool operator==(const Snapshot &) const = default;
};

/// A snapshot that changed one file, with the file's name in that snapshot: it may have been
/// renamed since, so `path` is what to read from `snapshot`.
struct FileVersion {
    Snapshot snapshot;
    QString path;

    bool operator==(const FileVersion &) const = default;
};

// A version (branch) and the snapshot it currently points at.
struct VersionTip {
    QString name;
    QString snapshotId;

    bool operator==(const VersionTip &) const = default;
};

} // namespace gitease::core
