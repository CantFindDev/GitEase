#pragma once

#include <QDateTime>
#include <QString>

#include <memory>

namespace gitease::core {

class ScriptedGitOperation;

namespace SafetyPoints {

inline const QString kRefPrefix = QStringLiteral("refs/gitease/backup/");

// e.g. "refs/gitease/backup/20260917-081530-123-discard"
QString makeRefName(const QString &action, const QDateTime &when);

// Adds steps that save every file in the project folder (including new, not-yet-tracked files;
// excluding ignored ones) as a hidden commit under refs/gitease/backup/.
// Uses a temporary index, so the user's files and Git's staging area are left untouched.
// If `createdRef` is given, it receives the new ref name once the backup exists.
void addCreateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &action,
                    std::shared_ptr<QString> createdRef = {});

} // namespace SafetyPoints
} // namespace gitease::core
