#pragma once

#include <QByteArray>
#include <QVersionNumber>

namespace gitease::core {

// Oldest git GitEase supports: needs `restore`, porcelain v2 branch headers and
// --pathspec-from-file on add/commit/restore (safe for any number of files and any file name).
inline const QVersionNumber kMinimumGitVersion(2, 30, 0);

// "git version 2.53.0.windows.2" -> 2.53.0 ; returns a null version if unrecognized.
QVersionNumber parseGitVersion(const QByteArray &output);

// "git-lfs/3.7.1 (GitHub; windows amd64; go 1.25.1)" -> 3.7.1
QVersionNumber parseLfsVersion(const QByteArray &output);

} // namespace gitease::core
