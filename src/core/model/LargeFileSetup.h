#pragma once

#include <QStringList>

namespace gitease::core {

// How the open project stores big files (photos, videos, 3D scenes) right now.
struct LargeFileSetup {
    bool available = false;      // Git LFS works on this computer
    QStringList trackedPatterns; // the patterns .gitattributes hands to Git LFS

    bool usedHere() const { return !trackedPatterns.isEmpty(); }
};

} // namespace gitease::core
