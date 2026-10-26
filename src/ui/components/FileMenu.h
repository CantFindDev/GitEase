#pragma once

#include <QString>

#include <functional>

class QMenu;
class QWidget;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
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

/// Opens the file at `absolute` in its usual program. When someone else reserved it in `state`'s
/// project, first says it is read-only on this computer and asks whether to open it anyway
/// (docs/17 TA-4). `state` may be null: the file then just opens.
void openOnDisk(QWidget *parent, const core::RepositoryState *state, const QString &absolute);

/// Adds "Reserve this file" or "Give it back" to `menu`, running `run` when chosen. A file somebody
/// else reserved gets nothing, since only they can give it back; neither does one that `reservable` rules out.
void addReserveAction(QMenu &menu, const core::FileLock *lock, bool reservable, bool idle, std::function<void()> run);

} // namespace gitease::ui
