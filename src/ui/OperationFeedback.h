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

/// The words for an operation's stage (GitOperation::stageChanged), e.g. "Getting 2 changes…";
/// `percent` is added when it is 0 or more. Empty for a stage with no words.
QString stageText(const QString &stage, int count, int percent = -1);

// Like onFinished, but failures with a user-facing error are shown in an ErrorDialog.
void whenSucceeded(QWidget *dialogParent, core::GitOperation *operation, std::function<void()> onSuccess);

} // namespace gitease::ui
