#pragma once

#include <QString>

namespace gitease::core::VersionNames {

// Turns what the user typed ("Cover ideas") into a valid version (branch) name ("Cover-ideas"):
// spaces become dashes, characters Git doesn't allow are dropped, and leading/trailing punctuation
// is trimmed. Letters from any language are kept. Returns an empty string if nothing usable is left.
QString fromUserText(const QString &text);

// A readable default for a version started from an old snapshot, e.g. "from-opening-paragraph".
QString suggestionFromSubject(const QString &subject);

} // namespace gitease::core::VersionNames
