#pragma once

#include "ui/KeptWorkText.h"

#include <QString>

class QWidget;

namespace gitease::core {
class IGitBackend;
struct Snapshot;
}

namespace gitease::ui {

/// Asks, saying what leaves the version and that a copy is kept, then makes `snapshot` the latest
/// one of `version` on this computer (docs/05) and offers Undo through `undo`.
void confirmAndRewind(QWidget *parent, core::IGitBackend &backend, const core::Snapshot &snapshot, const QString &version,
                      UndoPresenter undo);

/// The same for snapshots that are online (Advanced mode): warns what it does to everyone's copy,
/// asks for the version's name to be typed, then rewinds `version` online as well.
void confirmAndRewindForEveryone(QWidget *parent, core::IGitBackend &backend, const core::Snapshot &snapshot, const QString &version,
                                 UndoPresenter undo);

/// Advanced mode: warns what it does to the online copy and everyone's own, asks for the version's
/// name to be typed, then syncs `version` with this computer's snapshots first (`keepOnlineSnapshots`)
/// or replaces the online version with this computer's.
void confirmAndOverwriteOnline(QWidget *parent, core::IGitBackend &backend, const QString &version, bool keepOnlineSnapshots);

} // namespace gitease::ui
