#pragma once

#include <QString>

namespace gitease::ui {

// How long things are allowed to move for. The durations live in the theme files (docs/09); this
// decides whether they are used at all, because an animation is optional and the person's own
// setting always wins (docs/07).
namespace Motion {

// Turns every animation off or on. Application sets it from the operating system's "reduce motion"
// setting and from the Reduce animations switch in Settings.
void setEnabled(bool enabled);
bool enabled();

// The duration for a motion token ("fast", "normal", "slow") in milliseconds, or 0 when animations
// are off -- and 0 means "do it now", never "wait forever".
int duration(const QString &token);

} // namespace Motion
} // namespace gitease::ui
