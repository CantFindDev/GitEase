#pragma once

#include <QString>
#include <QStringList>

namespace gitease::core::ConsoleHistory {

/// How many command lines are kept per project.
constexpr int kKept = 200;

/// The Git console's earlier command lines for the project whose local folder is `localFolder`, oldest first.
QStringList read(const QString &localFolder);
/// Keeps the newest kKept of `lines` in `localFolder`, written at once so a crash loses nothing.
bool write(const QString &localFolder, const QStringList &lines);

} // namespace gitease::core::ConsoleHistory
