#pragma once

#include <QString>

#include <optional>

namespace gitease::core {

struct ProgressUpdate {
    QString phase; // e.g. "Receiving objects"
    int percent = 0;
};

// Parses one line of git's --progress output, such as "Receiving objects:  45% (9/20)".
std::optional<ProgressUpdate> parseProgressLine(const QString &line);

} // namespace gitease::core
