#pragma once

#include <QList>
#include <QString>

namespace gitease::core {

/// One file of the project as the File tree lists it.
struct ProjectFile {
    QString path;       ///< repository-relative, '/' separators
    qint64 size = -1;   ///< bytes; -1 when not read (the project folder's sizes come from disk)
};

/// Which copy of the project the File tree shows.
enum class ProjectSide {
    ThisComputer, ///< the project folder: saved files and new ones, ignored files left out
    Online,       ///< the online copy of the version being worked on, as of the last check
};

/// The whole project as one side has it.
struct ProjectFiles {
    ProjectSide side = ProjectSide::ThisComputer;
    bool available = true; ///< false when there is no online copy of this version to show
    QList<ProjectFile> files;
};

} // namespace gitease::core
