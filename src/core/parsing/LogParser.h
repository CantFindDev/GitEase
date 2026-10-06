#pragma once

#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QStringList>

#include <optional>

namespace gitease::core {

// Arguments for `git log` that produce output parseLog() understands.
QStringList logFormatArguments();

// Parses `git log -z` output made with logFormatArguments(). nullopt if malformed.
std::optional<QList<Snapshot>> parseLog(const QByteArray &output);

// Parses `git diff-tree -r -z -M --name-status` output into changed files. nullopt if malformed.
std::optional<QList<FileChange>> parseNameStatus(const QByteArray &output);

/// Arguments for `git log --follow` that list, per snapshot, the name one file had in it; the
/// caller appends `-- <path>`. parseFollowPaths() reads the output.
QStringList followPathArguments();

/// Parses followPathArguments() output (per snapshot: 0x01, its id, NUL, a newline, the status,
/// NUL, the path, NUL, and a second path for a rename or copy) into snapshot id -> the file's name
/// in it. nullopt if malformed.
std::optional<QHash<QString, QString>> parseFollowPaths(const QByteArray &output);

// Arguments for `git for-each-ref` that produce output parseVersionTips() understands.
QStringList versionTipArguments();
// Arguments for `git for-each-ref` listing server `remote`'s versions (`<remote>/<name>`) by their
// own name, in the format parseVersionTips() understands. Its "HEAD" pointer is left to the caller.
QStringList onlineTipArguments(const QString &remote);

// Parses version (branch) names and the snapshot each points at.
QList<VersionTip> parseVersionTips(const QByteArray &output);

} // namespace gitease::core
