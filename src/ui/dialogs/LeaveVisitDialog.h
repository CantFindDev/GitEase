#pragma once

#include <QList>

#include <functional>

class QWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

/// How GitEase is being left, which sets the words on the buttons.
enum class Leaving { Close, Quit };

/// Asks before leaving projects that still show an old snapshot (docs/03, Time shifting): return
/// to the latest first, leave as they are, or stay. Calls `leave` from the event loop unless staying.
void confirmLeavingVisits(QWidget *parent, const QList<core::IGitBackend *> &visiting, Leaving leaving,
                          std::function<void()> leave);

} // namespace gitease::ui
