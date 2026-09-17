#pragma once

#include <QString>

#include <optional>

namespace gitease::core::FileSystemProbe {

// Whether names inside `directory` are case-sensitive. Decided at runtime (never by OS),
// because macOS and Windows folders can be either. Reads only; creates no files.
// Returns nullopt if the folder has no entry with letters to test against.
std::optional<bool> isCaseSensitive(const QString &directory);

} // namespace gitease::core::FileSystemProbe
