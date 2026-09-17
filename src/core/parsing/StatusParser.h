#pragma once

#include "core/model/RepoStatus.h"

#include <QByteArray>

#include <optional>

namespace gitease::core {

// Parses the output of: git status --porcelain=v2 -z --branch
// Returns nullopt if the output is not in the expected format.
std::optional<RepoStatus> parseStatus(const QByteArray &output);

} // namespace gitease::core
