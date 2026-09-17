#pragma once

#include <QString>

namespace gitease::core {

// What GitEase found when the user picked a folder.
struct FolderInspection {
    enum class Kind {
        RepositoryRoot,    // ready to open
        InsideRepository,  // a subfolder; repositoryRoot says which project it belongs to
        NotRepository,     // offer to start tracking it
        Unsupported,       // bare repository or the .git folder itself
        Missing,           // folder doesn't exist
    };

    Kind kind = Kind::Missing;
    QString folder;
    QString repositoryRoot;
};

} // namespace gitease::core
