#pragma once

#include "core/model/FileLock.h"

#include <QByteArray>
#include <QList>

#include <optional>

namespace gitease::core {

// The answer of `git lfs locks --json` (a plain list) or `git lfs locks --verify --json`
// ({"ours": [...], "theirs": [...]}, which also says which locks are the user's own).
// Nothing (std::nullopt) when the answer isn't the JSON GitEase expects -> GE-900.
std::optional<QList<FileLock>> parseLocks(const QByteArray &json);

} // namespace gitease::core
