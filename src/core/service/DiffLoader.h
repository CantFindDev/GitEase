#pragma once

#include "core/model/FileDiff.h"

#include <functional>

namespace gitease::core {

class ScriptedGitOperation;

namespace DiffLoader {

inline constexpr qint64 kMaxTextBytes = 4 * 1024 * 1024;
inline constexpr qint64 kMaxImageBytes = 64 * 1024 * 1024;
// Videos and 3D models from a snapshot are copied out to a temporary file; past this they are not.
inline constexpr qint64 kMaxMediaBytes = 512 * 1024 * 1024;
inline constexpr int kMaxLines = 20000;

// The two sides being compared.
struct Revisions {
    QString before = QStringLiteral("HEAD"); // a snapshot id or "HEAD"; empty = nothing before (first snapshot)
    QString after;                           // a snapshot id; empty = the files in the project folder now
    bool yoursIsStage3 = false;              // files both sides changed while syncing: git's "ours" is the online side
};

// Adds steps that work out what to preview for `file` between the two sides.
void addSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const FileChange &file,
              const Revisions &revisions, std::function<void(const FileDiff &)> onResult);

} // namespace DiffLoader
} // namespace gitease::core
