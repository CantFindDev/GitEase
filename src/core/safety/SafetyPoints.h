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

/// How recent a backup must be for the next one with the same reason to be folded into it, in seconds.
inline constexpr int kFoldSeconds = 10 * 60;

/// The backup a new one for `reason` on `versionName` may be folded into: the newest backup, when it
/// has that reason and version and is at most kFoldSeconds old at `now`.
std::optional<PutAsideEntry> foldTarget(const QList<PutAsideEntry> &entries, const QString &reason,
                                        const QString &versionName, const QDateTime &now);

/// The paths a folded backup takes from the previous one (those it kept that are not changed now), or
/// nothing when a path it kept is changed again with other content, since folding would lose that copy.
std::optional<QSet<QString>> foldFromPrevious(const QSet<QString> &keptBefore, const QSet<QString> &changedNow,
                                              const QSet<QString> &differ);

/// Like addCreateSteps, but folds `previous` (from foldTarget) into the new backup and forgets it when
/// that loses nothing, so back-to-back discards leave one backup. Otherwise both are kept.
void addCreateFoldingSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, const PutAsideEntry &previous,
                           std::shared_ptr<QString> createdRef = {});

/// `entries` for a timeline: of each kind on each snapshot only the newest stays, counting the others
/// in its foldedCount. Order is kept.
QList<PutAsideEntry> foldForTimeline(const QList<PutAsideEntry> &entries);

/// The paths in `git ls-files -v -z` output that git was told to stop looking at (skip-worktree `S`, or
/// assume-unchanged, a lowercase letter); as a NUL-separated list for `update-index -z --stdin`.
QByteArray hiddenFiles(const QByteArray &lsFilesVerbose);

/// Makes git look at every file again: clears skip-worktree and assume-unchanged, which hide a file's
/// changes from Changed files and from putting work aside while still blocking a switch. Files are not
/// touched. A sparse project keeps them (they are how it leaves folders out).
void addRevealHiddenFilesSteps(ScriptedGitOperation &operation, const QString &repositoryRoot);

// Moves all unsaved changes (including new files) out of the project folder into refs/gitease/aside/,
// leaving the folder exactly like the current snapshot. Does nothing if there are no changes;
// `createdRef` then stays empty. Needs at least one snapshot. With `paths`, only those files go.
void addPutAsideSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                      const QString &versionName, std::shared_ptr<QString> createdRef = {},
                      const QStringList &paths = {});

/// After a program changed files in the folder right after `keptRef` was put aside: puts those changes
/// aside too and joins both into one entry (the older work with the newer files on top), so bringing
/// back gives the folder as it was. `keptRef` then names the joined entry; empty, it names the new one.
void addPutAsideAgainSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, std::shared_ptr<QString> keptRef);

/// Saves the whole folder under `ref`, a name the put-aside list does not read, replacing what was there.
/// Used to put the folder back exactly as it was when a bring-back is cancelled.
void addKeepStateSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &ref);

/// Keeps the files of snapshot `tip` as a safety backup on `base`, so bringing it back gives every change
/// from `base` to `tip` as unsaved work. Used for the snapshots a rewind takes off a version.
void addKeepSnapshotsSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const QString &reason,
                           const QString &versionName, const QString &base, const QString &tip);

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
