#pragma once

#include "core/local/ProjectConfig.h"
#include "core/model/FileChange.h"
#include "core/model/FileLock.h"

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// Reserving files by itself when someone changes them, and giving them back after Sync
/// (docs/17 TA-3). Pure: no git, no files, no widgets.
namespace AutoReserve {

/// The file kept in RepositoryState::localFolder() naming the reservations GitEase took by itself.
inline constexpr QLatin1StringView kRecordFile{"autoreserved.json"};

/// The text files that can't be put together line by line (scenes, prefabs, materials), reserved
/// as well when the project's settings say so.
const QStringList &textKindPatterns();

/// True when `version` matches one of `patterns` ("release/*", "main"); capital letters count.
bool versionIsOff(const QString &version, const QStringList &patterns);

/// True when `path` is inside one of `folders` (repo-relative, '/' separators, with or without a
/// trailing slash).
bool inSkippedFolder(const QString &path, const QStringList &folders);

/// The paths to reserve now among `files` (the unsaved changes): the ones of a big-file kind
/// (`bigPatterns`, from .gitattributes) or, with textKinds, a text kind, that history already
/// has (changed, deleted or renamed; a renamed file under its old name), that nobody holds yet
/// and that were not tried already in `tried`. Empty while it is off, or off for `version`.
QStringList toReserve(const QList<FileChange> &files, const QStringList &bigPatterns, const ProjectConfig::AutoReserve &settings,
                      const QString &version, const QList<FileLock> &locks, const QSet<QString> &tried);

/// The paths in `autoReserved` to give back: still held by this person, and no unsaved change
/// in `files` touches them any more. Reservations taken by hand are never in `autoReserved`.
QStringList toGiveBack(const QStringList &autoReserved, const QList<FileLock> &locks, const QList<FileChange> &files);

/// `autoReserved` without the paths this person no longer holds (given back by hand, or by
/// someone with the right to). Kept as it is while `locks` is empty: the list may not be loaded.
QStringList stillHeld(const QStringList &autoReserved, const QList<FileLock> &locks);

/// The paths in the record file's contents; nothing for a missing or broken file.
QStringList readRecord(const QByteArray &json);
/// The record file's contents for `paths`.
QByteArray record(const QStringList &paths);

} // namespace AutoReserve

} // namespace gitease::core
