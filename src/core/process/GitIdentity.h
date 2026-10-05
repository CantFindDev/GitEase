#pragma once

#include <QMap>
#include <QString>

namespace gitease::core {

// The active GitEase profile's name and email (docs/08). While a profile has both, every git command
// GitEase runs gets them as command-line-level settings through the environment (GIT_CONFIG_COUNT,
// git 2.31+), so snapshots are saved as that profile in every project, whatever the person's global
// or a project's own git settings say, and the person's git settings files are never changed. Not
// `-c` on the command line: macOS splits accented letters in arguments (İ → I + dot), and git keeps
// them that way. A profile without both leaves git's own identity alone.
class GitIdentity {
public:
    static void set(const QString &name, const QString &email);
    static QString name();
    static QString email();
    /// Added to every git command's environment; empty while the profile has no name or email.
    static QMap<QString, QString> environment();
};

} // namespace gitease::core
