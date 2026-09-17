#pragma once

#include "core/errors/UserFacingError.h"

#include <functional>

class QObject;
class QWidget;

namespace gitease::core {
class GitOperation;
}

namespace gitease::ui {

// Calls exactly one handler once `operation` finishes, from the event loop (so handlers may open
// dialogs). A cancelled operation reports a failure whose error has Kind::None.
void onFinished(QObject *context, core::GitOperation *operation, std::function<void()> onSuccess,
                std::function<void(const core::UserFacingError &)> onFailure);

// Like onFinished, but failures with a user-facing error are shown in an ErrorDialog.
void whenSucceeded(QWidget *dialogParent, core::GitOperation *operation, std::function<void()> onSuccess);

} // namespace gitease::ui
