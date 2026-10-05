#pragma once

#include <QString>

#include <functional>

class QMenu;
class QWidget;

namespace gitease::core {
class IGitBackend;
struct FileLock;
}

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

/// Adds Open in the usual program, Edit here… and Show in folder for the project file `path`
/// (relative to the project) to `menu`; each is greyed out while the file is not on this computer.
void addFileOpenActions(QMenu &menu, QWidget *parent, core::IGitBackend &backend, const platform::IPlatform &platform,
                        const QString &path);

/// Adds "Reserve this file" or "Give it back" to `menu`, running `run` when chosen. A file somebody
/// else reserved gets nothing, since only they can give it back; neither does one that `reservable` rules out.
void addReserveAction(QMenu &menu, const core::FileLock *lock, bool reservable, bool idle, std::function<void()> run);

} // namespace gitease::ui
