#pragma once

#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"

#include <QByteArray>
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

// Arguments for `git for-each-ref` that produce output parseVersionTips() understands.
QStringList versionTipArguments();

// Parses version (branch) names and the snapshot each points at.
QList<VersionTip> parseVersionTips(const QByteArray &output);

} // namespace gitease::core
