#pragma once

#include "core/errors/UserFacingError.h"
#include "core/process/GitCommand.h"

namespace gitease::core {

// Turns git's raw failure output into a friendly message with a suggested next step.
class GitErrorTranslator {
public:
    static UserFacingError translate(const GitCommand &command, const GitResult &result);

    // For output git produced successfully but GitEase couldn't understand.
    static UserFacingError unexpectedOutput(const GitCommand &command, const GitResult &result);

    static QString formatDetails(const GitCommand &command, const GitResult &result);
};

} // namespace gitease::core
