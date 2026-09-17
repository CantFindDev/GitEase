#pragma once

#include <optional>

namespace gitease::app {

// When git starts GitEase to ask for the GitHub user name or password (GIT_ASKPASS), answers from the
// OS keychain and returns the exit code. Returns nothing when GitEase was started normally.
std::optional<int> runAskPassIfRequested(int argc, char *argv[]);

} // namespace gitease::app
