#pragma once

#include "core/model/PutAsideEntry.h"

#include <QString>

#include <functional>

namespace gitease::ui {

// Plain-language names for kept work, shared by the timeline and the Put aside tab.
namespace KeptWorkText {

QString title(const core::PutAsideEntry &entry);   // e.g. "Unsaved work from \"main\""
QString reason(const core::PutAsideEntry &entry);  // e.g. "kept when you switched versions"

} // namespace KeptWorkText

// Shows an "Undo" offer for the action that just happened (the repository page owns the bar).
using UndoPresenter = std::function<void(const QString &message, std::function<void()> undo)>;

} // namespace gitease::ui
