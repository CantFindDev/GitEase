#pragma once

#include "core/model/FileDiff.h"

#include <functional>

namespace gitease::core {

class ScriptedGitOperation;

namespace DiffLoader {

inline constexpr qint64 kMaxTextBytes = 4 * 1024 * 1024;
inline constexpr qint64 kMaxImageBytes = 64 * 1024 * 1024;
inline constexpr int kMaxLines = 20000;

// Adds steps that work out what to preview for `file` compared with the last snapshot.
// `hasSnapshot` is false in a brand-new project, where every file is new.
void addSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const FileChange &file,
              bool hasSnapshot, std::function<void(const FileDiff &)> onResult);

} // namespace DiffLoader
} // namespace gitease::core
