#pragma once

#include <QString>

namespace gitease::core {

// Where GitEase's hand-editable data files live: i18n/, themes/, icons/ and hosts/.
// A debug build prefers the copy in the source tree, so editing a file and saving it is enough to
// see the change; an installed build uses the copy shipped beside the program.
namespace ResourcePaths {

// The folder holding the resource files, or empty when this build can't find one.
QString directory();

// An absolute path to `relative` inside the resource folder ("i18n/en.json"),
// or empty when the folder is missing.
QString file(const QString &relative);

// Makes every lookup use `path` instead of searching for one; an empty string restores the
// search. Tests use this to point at a temporary folder.
void setOverride(const QString &path);

} // namespace ResourcePaths
} // namespace gitease::core
