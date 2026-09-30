#pragma once

#include "core/model/PutAsideEntry.h"

#include <QByteArray>
#include <QDateTime>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace gitease::core {

class ScriptedGitOperation;

// Keeping work safe. Everything is stored as "stash-like" commits (parents: the snapshot it was based
// on, then an index commit), so `git stash apply <commit>` can bring it back onto any snapshot with a
// proper three-way merge. Refs keep them alive: refs/gitease/aside/* and refs/gitease/backup/*.
namespace SafetyPoints {

inline const QString kRefPrefix = QStringLiteral("refs/gitease/backup/");
inline const QString kAsidePrefix = QStringLiteral("refs/gitease/aside/");

// e.g. "refs/gitease/backup/20260917-081530-123-a1b2-discard"
QString makeRefName(const QString &action, const QDateTime &when,
                    PutAsideEntry::Kind kind = PutAsideEntry::Kind::Backup);

// Commit subject that records what the entry is: "GitEase|<put-aside|backup>|<reason>|<version>".
QString makeMessage(PutAsideEntry::Kind kind, const QString &reason, const QString &versionName);

// Arguments for `git for-each-ref` listing all entries, newest first, and the parser for its output.
QStringList listArguments();
QList<PutAsideEntry> parseEntries(const QByteArray &output);

// Saves every file in the project folder (including new, not-yet-tracked files; excluding ignored
// ones) as a backup under refs/gitease/backup/. Uses a temporary index, so the user's files and
// Git's staging area are left untouched. `createdRef` receives the new ref name.
void addCreateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                    const QString &versionName = {}, std::shared_ptr<QString> createdRef = {});

// Moves all unsaved changes (including new files) out of the project folder into refs/gitease/aside/,
// leaving the folder exactly like the current snapshot. Does nothing if there are no changes;
// `createdRef` then stays empty. Needs at least one snapshot.
void addPutAsideSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                      const QString &versionName, std::shared_ptr<QString> createdRef = {});

/// Saves the whole folder under `ref`, a name the put-aside list does not read, replacing what was there.
/// Used to put the folder back exactly as it was when a bring-back is cancelled.
void addKeepStateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &ref);

/// The two halves of a kept entry, as stash-shaped commits; an id is empty when that half holds nothing.
struct Split {
    QString taken; ///< only the files taken out
    QString rest;  ///< everything not removed, with the entry's own message and date
};

/// Splits `entry` without touching the folder or the index. `take` (a subset of `remove`) goes into
/// `taken`; everything outside `remove` stays in `rest`. Paths name either side of a rename.
void addSplitSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const PutAsideEntry &entry,
                   const QSet<QString> &take, const QSet<QString> &remove, std::shared_ptr<Split> split);

} // namespace SafetyPoints
} // namespace gitease::core
