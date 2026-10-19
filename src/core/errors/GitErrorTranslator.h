#pragma once

#include "core/errors/UserFacingError.h"
#include "core/process/GitCommand.h"

#include <QStringList>

namespace gitease::core {

// Turns git's raw failure output into a friendly message with a suggested next step.
class GitErrorTranslator {
public:
    static UserFacingError translate(const GitCommand &command, const GitResult &result);

    // For output git produced successfully but GitEase couldn't understand.
    static UserFacingError unexpectedOutput(const GitCommand &command, const GitResult &result);

    static QString formatDetails(const GitCommand &command, const GitResult &result);

    /// The files git lists as in the way ("would be overwritten by checkout:" and the like), one per
    /// tab-indented line, in git's order. Empty when git named none.
    static QStringList filesInTheWay(const QString &standardError);

    /// `error` from a switch that came right after GitEase put the unsaved work aside: files git still
    /// found changed were changed by another program meanwhile (GE-206). Any other error is returned as it is.
    static UserFacingError changedMeanwhile(UserFacingError error);
};

} // namespace gitease::core
