#pragma once

#include <QString>

class QProcessEnvironment;

namespace gitease::platform {

// The Git and Git LFS that GitEase ships with, so somebody who has never installed a developer tool
// can still use it. They live next to the program (inside Contents/Resources in a macOS bundle) and
// are only used when the computer has nothing better: a Git that is already installed and new enough
// is always preferred, because it is the one the person's other programs use too.
//
// tools/fetch-runtime.ps1 (and fetch-runtime.sh) put them there; every folder here may be missing,
// which simply means this copy of GitEase was built without them.
namespace BundledRuntime {

// The folder holding the shipped tools, or empty when this build has none.
QString directory();

// The folder holding the shipped git executable, or empty when git isn't shipped (macOS and Linux
// always have one of their own).
QString gitDirectory();

// The folder holding the shipped git-lfs executable, or empty when it isn't shipped.
QString gitLfsDirectory();

// Puts the shipped tools at the end of PATH, so git finds git-lfs even when only git is installed.
// Anything already installed keeps winning, because it comes first.
void addToPath(QProcessEnvironment &environment);

} // namespace BundledRuntime
} // namespace gitease::platform
