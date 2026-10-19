#include "core/service/GitService.h"
// GitService: fixing the wording of snapshots nobody else has yet (docs/03, Case A), and
// reversing a snapshot with a new one (docs/05, the Undo fallback for what is already online),
// and rewinding a version to an older snapshot while nobody else has the later ones.

#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/model/SnapshotTags.h"
#include "core/parsing/CommitObject.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QHash>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

/// Fails `self` with git's own answer to `command` when it didn't succeed; true when it did.
bool succeededOrFail(ScriptedGitOperation &self, const GitCommand &command, const GitResult &result)
{
    if (!result.succeeded())
        self.failWith(command, result);
    return result.succeeded();
}

} // namespace

void GitService::addRewordSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                const Snapshot &snapshot, const QString &message, std::shared_ptr<Rewording> work)
{
    const GitCommand head{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("HEAD")}, root};
    operation.addCommand(head, [work, head](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, head, result))
            work->oldHead = firstLine(result.standardOutput);
    });

    const GitCommand onThisVersion{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), snapshot.id, QStringLiteral("HEAD")}, root};
    operation.addCommand(onThisVersion, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(blocked(QStringLiteral("guard_wordingNotOnThisVersion")));
    });

    const GitCommand merges{{QStringLiteral("rev-list"), QStringLiteral("--min-parents=2"), snapshot.id + QStringLiteral("..HEAD")}, root};
    operation.addCommand(merges, [merges](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, merges, result) && !result.standardOutput.trimmed().isEmpty())
            self.failWith(blocked(QStringLiteral("guard_wordingAcrossBringIn")));
    });

    const GitCommand later{{QStringLiteral("rev-list"), QStringLiteral("--reverse"), snapshot.id + QStringLiteral("..HEAD")}, root};
    operation.addCommand(later, [work, later, snapshot](ScriptedGitOperation &self, const GitResult &result) {
        if (!succeededOrFail(self, later, result))
            return;
        work->commits = {snapshot.id};
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            if (!line.trimmed().isEmpty())
                work->commits.append(QString::fromLatin1(line.trimmed()));
        }
    });

    operation.addAction([this, root, version, message, work](ScriptedGitOperation &self) {
        for (qsizetype i = 0; i < work->commits.size(); ++i) {
            const QString id = work->commits.at(i);
            const bool isTarget = i == 0;
            const GitCommand read{{QStringLiteral("cat-file"), QStringLiteral("commit"), id}, root};
            self.addCommand(read, [root, read, id, isTarget, message, work](ScriptedGitOperation &step, const GitResult &result) {
                if (!succeededOrFail(step, read, result))
                    return;
                const std::optional<CommitObject> commit = parseCommitObject(result.standardOutput);
                if (!commit) {
                    step.failWith(GitErrorTranslator::unexpectedOutput(read, result));
                    return;
                }
                QStringList arguments{QStringLiteral("commit-tree"), commit->tree};
                for (const QString &parent : commit->parents)
                    arguments << QStringLiteral("-p") << work->copy.value(parent, parent);
                arguments << QStringLiteral("-F") << QStringLiteral("-");
                GitCommand make = writeCommand(root, arguments);
                make.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_NAME"), commit->authorName);
                make.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_EMAIL"), commit->authorEmail);
                make.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_DATE"), commit->authorDate);
                make.standardInput = isTarget ? message.toUtf8() : commit->message;
                if (isTarget && !make.standardInput.endsWith('\n'))
                    make.standardInput += '\n';
                step.addCommand(make, [make, id, work](ScriptedGitOperation &made, const GitResult &answer) {
                    if (succeededOrFail(made, make, answer))
                        work->copy.insert(id, firstLine(answer.standardOutput));
                });
            });
        }
        self.addAction([this, root, version, work](ScriptedGitOperation &finish) {
            const QString newHead = work->copy.value(work->commits.constLast());
            work->newHead = newHead;
            const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
            finish.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                                  QStringLiteral("refs/gitease/before-wording/%1-%2").arg(stamp, version),
                                                  work->oldHead}));
            const GitCommand move = writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("refs/heads/") + localBranch(version),
                                                        newHead, work->oldHead});
            finish.addCommand(move, [move](ScriptedGitOperation &moved, const GitResult &result) {
                if (!result.succeeded())
                    moved.failWith(blocked(QStringLiteral("guard_wordingVersionMoved")));
            });
        });
    });
}

// The new commits are made with `commit-tree` from the very same trees, so the project folder, the
// staged files and any unsaved work stay exactly as they are; only the version's pointer moves, and
// only if nobody moved it meanwhile (`update-ref <new> <old>`).
GitOperation *GitService::fixSnapshotWording(const Snapshot &snapshot, const QString &message,
                                             std::function<void(const QString &before, const QString &after)> onDone)
{
    const QString description = L(QStringLiteral("operation.fixingWording"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_needFirstSnapshot"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeFixingWording"))));
    if (message.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingNeedsTitle"))));
    if (!m_state->notesOn(snapshot.id).isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingHasNotes"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;

    addIdentityCheckSteps(*operation, root);

    const GitCommand online{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                             QStringLiteral("--contains"), snapshot.id, QStringLiteral("refs/remotes/")},
                            root};
    operation->addCommand(online, [online](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, online, result) && !result.standardOutput.trimmed().isEmpty())
            self.failWith(blocked(QStringLiteral("guard_wordingAlreadyOnline")));
    });

    auto work = std::make_shared<Rewording>();
    addRewordSteps(*operation, root, version, snapshot, message, work);
    operation->addAction([this, work, onDone](ScriptedGitOperation &self) {
        if (onDone)
            onDone(work->oldHead, work->newHead);
        addStatusSteps(self);
    });
    return enqueue(operation);
}

GitOperation *GitService::undoFixWording(const QString &version, const QString &rewrittenTip, const QString &originalTip)
{
    const QString description = L(QStringLiteral("operation.undoingWording"));
    if (!m_state->isOpen() || version.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingUndoTooLate"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const GitCommand move = writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("refs/heads/") + localBranch(version),
                                                originalTip, rewrittenTip});
    operation->addCommand(move, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(blocked(QStringLiteral("guard_wordingUndoTooLate")));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

// Unsaved work is put aside first, because reversing writes into the files, and comes back after,
// onto the new snapshot. A reversal that clashes with later changes is called off whole.
GitOperation *GitService::reverseSnapshot(const Snapshot &snapshot)
{
    const QString description = L(QStringLiteral("operation.reversingSnapshot"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_needFirstSnapshot"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeReversing"))));
    if (snapshot.isMerge())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_cantReverseBringIn"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    addIdentityCheckSteps(*operation, root);
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("reverse"), version);

    const GitCommand onThisVersion{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), snapshot.id, QStringLiteral("HEAD")}, root};
    operation->addCommand(onThisVersion, [this, root, version](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        addAutoBringBackSteps(self, root, version, false);
        addStatusSteps(self);
        self.addAction([](ScriptedGitOperation &step) { step.failWith(blocked(QStringLiteral("guard_wordingNotOnThisVersion"))); });
    });

    const GitCommand reverse = writeCommand(root, {QStringLiteral("revert"), QStringLiteral("--no-commit"), snapshot.id});
    operation->addCommand(reverse, [this, root, version](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        self.addCommand(writeCommand(root, {QStringLiteral("revert"), QStringLiteral("--abort")}), [](ScriptedGitOperation &, const GitResult &) {});
        addAutoBringBackSteps(self, root, version, false);
        addStatusSteps(self);
        self.addAction([](ScriptedGitOperation &step) { step.failWith(blocked(QStringLiteral("guard_reverseClashes"))); });
    });
    addCommitAllSteps(*operation, root,
                      L(QStringLiteral("snapshotMessage.reversed"), {{QStringLiteral("title"), SnapshotTags::shownTitle(snapshot.subject)}})
                          + QStringLiteral("\n\n")
                          + L(QStringLiteral("snapshotMessage.reversedBody"), {{QStringLiteral("id"), snapshot.id}}));
    addAutoBringBackSteps(*operation, root, version, true);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// Checked before anything changes: the snapshot is part of the version, and none of the snapshots
// after it is on any server (those are never rewritten; reversing is the way for them). Then unsaved
// work is put aside and stays there, a pointer keeps the version's old tip, and the version moves
// back with `reset --keep`, which refuses rather than overwrite a changed file.
GitOperation *GitService::rewindVersion(const Snapshot &snapshot, std::function<void(const QString &before, const QString &after)> onDone)
{
    const QString description = L(QStringLiteral("operation.rewindingVersion"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot() || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_needFirstSnapshot"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    const bool visiting = status.isVisiting();
    const QString version = visiting ? status.visitReturnVersion : status.versionName;
    if (version.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noVersionToReturnTo"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString branch = QStringLiteral("refs/heads/") + localBranch(version);
    auto oldTip = std::make_shared<QString>();

    const GitCommand tip{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), branch}, root};
    operation->addCommand(tip, [tip, oldTip](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, tip, result))
            *oldTip = firstLine(result.standardOutput);
    });
    const GitCommand onThisVersion{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), snapshot.id, branch}, root};
    operation->addCommand(onThisVersion, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(blocked(QStringLiteral("guard_wordingNotOnThisVersion")));
    });
    const QString later = snapshot.id + QStringLiteral("..") + branch;
    auto laterCount = std::make_shared<QString>();
    const GitCommand all{{QStringLiteral("rev-list"), QStringLiteral("--count"), later}, root};
    operation->addCommand(all, [all, laterCount](ScriptedGitOperation &self, const GitResult &result) {
        if (!succeededOrFail(self, all, result))
            return;
        *laterCount = firstLine(result.standardOutput);
        if (*laterCount == QLatin1StringView("0"))
            self.failWith(blocked(QStringLiteral("guard_rewindNothingAfter")));
    });
    const GitCommand onlyHere{{QStringLiteral("rev-list"), QStringLiteral("--count"), later, QStringLiteral("--not"), QStringLiteral("--remotes")}, root};
    operation->addCommand(onlyHere, [onlyHere, laterCount](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, onlyHere, result) && firstLine(result.standardOutput) != *laterCount)
            self.failWith(blocked(QStringLiteral("guard_rewindAlreadyOnline")));
    });

    if (visiting) {
        // As "Return to latest" does: what was edited while visiting is kept, never carried along.
        SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("visit-edits"), QString());
        operation->addCommand(writeCommand(root, {QStringLiteral("switch"), localBranch(version)}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    } else {
        operation->setCancelCleanup([this, root, version](ScriptedGitOperation &self) { addAutoBringBackSteps(self, root, version, false); });
        SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("rewind"), version);
    }

    operation->addAction([this, root, version, snapshot, visiting, oldTip, onDone](ScriptedGitOperation &self) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                            QStringLiteral("refs/gitease/before-rewind/%1-%2").arg(stamp, version), *oldTip}));
        const GitCommand move = writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), snapshot.id});
        self.addCommand(move, [this, root, version, visiting, move, snapshot, oldTip](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded()) {
                // The snapshots taken off show in Put aside as a safety backup, so they can be brought back from there.
                SafetyPoints::addKeepSnapshotsSteps(step, root, QStringLiteral("rewound"), version, snapshot.id, *oldTip);
                return;
            }
            const UserFacingError error = GitErrorTranslator::translate(move, result);
            if (!visiting)
                addAutoBringBackSteps(step, root, version, false);
            addStatusSteps(step);
            step.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
        });
        self.addAction([this, snapshot, oldTip, onDone](ScriptedGitOperation &step) {
            if (onDone)
                onDone(*oldTip, snapshot.id);
            addStatusSteps(step);
        });
    });
    return enqueue(operation);
}

// Only while the version still ends on the snapshot it was rewound to: anything saved since would
// leave the version otherwise. Work put aside by the rewind comes back onto the tip it was taken from.
GitOperation *GitService::undoRewind(const QString &version, const QString &rewoundTo, const QString &originalTip)
{
    const QString description = L(QStringLiteral("operation.undoingRewind"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || version.isEmpty() || status.isVisiting() || status.versionName != version || blockedWhileDeciding())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_rewindUndoTooLate"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const GitCommand head{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("HEAD")}, root};
    operation->addCommand(head, [rewoundTo](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded() || firstLine(result.standardOutput) != rewoundTo)
            self.failWith(blocked(QStringLiteral("guard_rewindUndoTooLate")));
    });
    operation->setCancelCleanup([this, root, version](ScriptedGitOperation &self) { addAutoBringBackSteps(self, root, version, false); });
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("rewind"), version);
    const GitCommand move = writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), originalTip});
    operation->addCommand(move, [this, root, version, move](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        const UserFacingError error = GitErrorTranslator::translate(move, result);
        addAutoBringBackSteps(self, root, version, false);
        addStatusSteps(self);
        self.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
    });
    addAutoBringBackSteps(*operation, root, version, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// Every refusal check of the caller runs before this, so a lock is never taken for nothing. An
// expired lock, or one of this person's own, is replaced: the lease is the commit last fetched.
void GitService::addTakeLockSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, const QString &reason,
                                  std::shared_ptr<QString> name, std::shared_ptr<QString> lockCommit)
{
    const QString myId = m_state->personalId();
    const QString remote = server();
    auto lock = std::make_shared<LockState>();
    addReadLockSteps(operation, root, lock);
    operation.addAction([this, root, remote, version, myId, lock, lockCommit, name, reason](ScriptedGitOperation &self) {
        if (const std::optional<HistoryLock> &held = m_state->historyLock()) {
            self.failWith(blocked(QStringLiteral("guard_historyLocked"), {{QStringLiteral("person"), held->ownerName}}));
            return;
        }
        HistoryLock mine;
        mine.ownerId = myId;
        mine.ownerName = *name;
        mine.version = version;
        mine.acquiredAt = QDateTime::currentDateTimeUtc();
        mine.expiresAt = mine.acquiredAt.addSecs(qint64(Coordination::kLockMinutes) * 60);
        mine.reason = reason;
        auto made = std::make_shared<QString>();
        addRecordCommitSteps(self, root, QStringLiteral("lock.json"), Coordination::serializeLock(mine),
                             QStringLiteral("GitEase history lock"), made);
        self.addAction([root, remote, lock, lockCommit, made](ScriptedGitOperation &step) {
            const GitCommand take = writeCommand(root, {QStringLiteral("push"),
                                                        QStringLiteral("--force-with-lease=") + QString(Coordination::kLockRef) + QLatin1Char(':') + lock->commit,
                                                        remote, *made + QLatin1Char(':') + QString(Coordination::kLockRef)});
            step.addCommand(take, [lockCommit, made](ScriptedGitOperation &taken, const GitResult &result) {
                if (!result.succeeded()) {
                    taken.failWith(blocked(QStringLiteral("guard_historyLockTaken")));
                    return;
                }
                *lockCommit = *made;
            });
        });
    });
}

void GitService::addForgetOldRewritesSteps(ScriptedGitOperation &operation, const QString &root)
{
    const QString remote = server();
    // The record's id is what follows the copies' folder (refs/gitease/online/rewrites/<id>).
    const QString copies = Coordination::rewritesCopy(remote);
    const QString strip = QStringLiteral("--format=%(refname:lstrip=%1)%00%(creatordate:unix)").arg(copies.count(QLatin1Char('/')));
    const GitCommand old{{QStringLiteral("for-each-ref"), strip, copies}, root};
    operation.addCommand(old, [root, remote](ScriptedGitOperation &self, const GitResult &result) {
        const qint64 cutoff = QDateTime::currentSecsSinceEpoch() - qint64(Coordination::kRecordDays) * 24 * 3600;
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> parts = line.split('\0');
            if (parts.size() != 2 || parts.at(1).toLongLong() >= cutoff)
                continue;
            const QString id = QString::fromUtf8(parts.at(0));
            self.addCommand(writeCommand(root, {QStringLiteral("push"), remote, QLatin1Char(':') + QString(Coordination::kRewritesRef) + id}),
                            [](ScriptedGitOperation &, const GitResult &) {});
        }
    });
}

// Strictly in this order (docs/13): take the lock, rewrite here, write the record, upload the
// version with --force-with-lease, upload the record, give the lock back. Anything failing before
// the upload puts this computer's copy back and gives the lock back; nothing online changed then.
GitOperation *GitService::fixOnlineSnapshotWording(const Snapshot &snapshot, const QString &message, const QString &reason)
{
    const QString description = L(QStringLiteral("operation.fixingOnlineWording"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot() || !status.hasOnlineCopy())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_notOnlineYet"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeFixingWording"))));
    if (message.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingNeedsTitle"))));
    if (!m_state->notesOn(snapshot.id).isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingHasNotes"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    const QString copy = localBranch(version);
    const QString remote = server();
    auto lockCommit = std::make_shared<QString>();
    auto name = std::make_shared<QString>();
    auto work = std::make_shared<Rewording>();
    auto recordCommit = std::make_shared<QString>();
    auto recordId = std::make_shared<QString>();
    operation->setCancelCleanup([this, root, lockCommit](ScriptedGitOperation &self) { addReleaseLockSteps(self, root, lockCommit); });

    addIdentityCheckSteps(*operation, root);
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                          [name](ScriptedGitOperation &, const GitResult &result) { *name = firstLine(result.standardOutput); });
    addFetchRefspecSteps(*operation, root);
    const GitCommand fetch = writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), remote});
    operation->addCommand(fetch, [fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(GitErrorTranslator::translate(fetch, result));
    });

    auto tips = std::make_shared<std::pair<QString, QString>>();
    operation->addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("HEAD"), onlineRef(version)}, root},
                          [tips](ScriptedGitOperation &self, const GitResult &result) {
                              const QStringList lines = QString::fromLatin1(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                              if (!result.succeeded() || lines.size() != 2 || lines.at(0) != lines.at(1)) {
                                  self.failWith(blocked(QStringLiteral("guard_syncBeforeFixingOnline")));
                                  return;
                              }
                              *tips = {lines.at(0), lines.at(1)};
                          });

    const GitCommand merges{{QStringLiteral("rev-list"), QStringLiteral("--min-parents=2"), snapshot.id + QStringLiteral("..HEAD")}, root};
    operation->addCommand(merges, [merges](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, merges, result) && !result.standardOutput.trimmed().isEmpty())
            self.failWith(blocked(QStringLiteral("guard_wordingAcrossBringIn")));
    });
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), snapshot.id, QStringLiteral("HEAD")}, root},
                          [](ScriptedGitOperation &self, const GitResult &result) {
                              if (!result.succeeded())
                                  self.failWith(blocked(QStringLiteral("guard_wordingNotOnThisVersion")));
                          });

    addTakeLockSteps(*operation, root, version, reason, name, lockCommit);

    addRewordSteps(*operation, root, version, snapshot, message, work);

    operation->addAction([this, root, version, work, name, recordCommit, recordId](ScriptedGitOperation &self) {
        RewriteRecord record;
        record.at = QDateTime::currentDateTimeUtc();
        record.id = record.at.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('-') + work->newHead.left(8);
        record.version = version;
        record.oldTip = work->oldHead;
        record.newTip = work->newHead;
        record.map = work->copy;
        record.byName = *name;
        *recordId = record.id;
        addRecordCommitSteps(self, root, QStringLiteral("rewrite.json"), Coordination::serializeRewrite(record),
                             QStringLiteral("GitEase rewrite record"), recordCommit);
    });

    operation->addAction([this, root, remote, version, copy, work, lockCommit](ScriptedGitOperation &self) {
        const GitCommand upload = writeCommand(root, {QStringLiteral("push"),
                                                      QStringLiteral("--force-with-lease=refs/heads/") + version + QLatin1Char(':') + work->oldHead,
                                                      remote,
                                                      QStringLiteral("refs/heads/") + copy + QStringLiteral(":refs/heads/") + version});
        self.addCommand(upload, [this, root, copy, work, lockCommit](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("refs/heads/") + copy, work->oldHead, work->newHead}),
                            [](ScriptedGitOperation &, const GitResult &) {});
            addReleaseLockSteps(step, root, lockCommit);
            addStatusSteps(step);
            step.addAction([](ScriptedGitOperation &last) { last.failWith(blocked(QStringLiteral("guard_rewordOnlineRejected"))); });
        });
    });

    operation->addAction([root, remote, recordCommit, recordId](ScriptedGitOperation &self) {
        self.addCommand(writeCommand(root, {QStringLiteral("push"), remote,
                                            *recordCommit + QLatin1Char(':') + QString(Coordination::kRewritesRef) + *recordId}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), Coordination::rewritesCopy(remote) + *recordId, *recordCommit}));
        self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                            QStringLiteral("gitease.rewriteapplied"), *recordId}));
    });

    addForgetOldRewritesSteps(*operation, root);
    addReleaseLockSteps(*operation, root, lockCommit);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// The same order as fixing online wording (docs/13): every check, the lock, the change here, the
// rewrite record, the upload with --force-with-lease, the record, the lock back. The record maps
// nothing: other computers move to the new tip or replay their own snapshots onto it. A refused
// upload puts this computer back exactly as it was.
GitOperation *GitService::rewindOnlineVersion(const Snapshot &snapshot, const QString &reason,
                                              std::function<void(const QString &before, const QString &after)> onDone)
{
    const QString description = L(QStringLiteral("operation.rewindingOnlineVersion"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot() || !status.hasOnlineCopy() || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_notOnlineYet"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeRewindingOnline"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    const QString copy = localBranch(version);
    const QString remote = server();
    auto lockCommit = std::make_shared<QString>();
    auto name = std::make_shared<QString>();
    auto oldTip = std::make_shared<QString>();
    auto recordCommit = std::make_shared<QString>();
    auto recordId = std::make_shared<QString>();
    operation->setCancelCleanup([this, root, version, lockCommit](ScriptedGitOperation &self) {
        addAutoBringBackSteps(self, root, version, false);
        addReleaseLockSteps(self, root, lockCommit);
    });

    addIdentityCheckSteps(*operation, root);
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                          [name](ScriptedGitOperation &, const GitResult &result) { *name = firstLine(result.standardOutput); });
    addFetchRefspecSteps(*operation, root);
    const GitCommand fetch = writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), remote});
    operation->addCommand(fetch, [fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(GitErrorTranslator::translate(fetch, result));
    });
    operation->addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("HEAD"), onlineRef(version)}, root},
                          [oldTip](ScriptedGitOperation &self, const GitResult &result) {
                              const QStringList lines = QString::fromLatin1(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                              if (!result.succeeded() || lines.size() != 2 || lines.at(0) != lines.at(1)) {
                                  self.failWith(blocked(QStringLiteral("guard_syncBeforeRewindingOnline")));
                                  return;
                              }
                              *oldTip = lines.at(0);
                          });
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), snapshot.id, QStringLiteral("HEAD")}, root},
                          [](ScriptedGitOperation &self, const GitResult &result) {
                              if (!result.succeeded())
                                  self.failWith(blocked(QStringLiteral("guard_wordingNotOnThisVersion")));
                          });
    operation->addAction([snapshot, oldTip](ScriptedGitOperation &self) {
        if (*oldTip == snapshot.id)
            self.failWith(blocked(QStringLiteral("guard_rewindNothingAfter")));
    });

    addTakeLockSteps(*operation, root, version, reason, name, lockCommit);
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("rewind"), version);

    operation->addAction([this, root, version, snapshot, oldTip, lockCommit](ScriptedGitOperation &self) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                            QStringLiteral("refs/gitease/before-rewind/%1-%2").arg(stamp, version), *oldTip}));
        const GitCommand move = writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), snapshot.id});
        self.addCommand(move, [this, root, version, move, lockCommit, snapshot, oldTip](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded()) {
                SafetyPoints::addKeepSnapshotsSteps(step, root, QStringLiteral("rewound"), version, snapshot.id, *oldTip);
                return;
            }
            const UserFacingError error = GitErrorTranslator::translate(move, result);
            addAutoBringBackSteps(step, root, version, false);
            addReleaseLockSteps(step, root, lockCommit);
            addStatusSteps(step);
            step.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
        });
    });

    operation->addAction([this, root, version, snapshot, oldTip, name, recordCommit, recordId](ScriptedGitOperation &self) {
        RewriteRecord record;
        record.at = QDateTime::currentDateTimeUtc();
        record.id = record.at.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('-') + snapshot.id.left(8);
        record.version = version;
        record.oldTip = *oldTip;
        record.newTip = snapshot.id;
        record.byName = *name;
        *recordId = record.id;
        addRecordCommitSteps(self, root, QStringLiteral("rewrite.json"), Coordination::serializeRewrite(record),
                             QStringLiteral("GitEase rewrite record"), recordCommit);
    });

    operation->addAction([this, root, remote, version, copy, oldTip, lockCommit](ScriptedGitOperation &self) {
        const GitCommand upload = writeCommand(root, {QStringLiteral("push"),
                                                      QStringLiteral("--force-with-lease=refs/heads/") + version + QLatin1Char(':') + *oldTip,
                                                      remote,
                                                      QStringLiteral("refs/heads/") + copy + QStringLiteral(":refs/heads/") + version});
        self.addCommand(upload, [this, root, version, oldTip, lockCommit](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            step.addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), *oldTip}),
                            [](ScriptedGitOperation &, const GitResult &) {});
            addAutoBringBackSteps(step, root, version, false);
            addReleaseLockSteps(step, root, lockCommit);
            addStatusSteps(step);
            step.addAction([](ScriptedGitOperation &last) { last.failWith(blocked(QStringLiteral("guard_rewindOnlineRejected"))); });
        });
    });

    operation->addAction([root, remote, recordCommit, recordId](ScriptedGitOperation &self) {
        self.addCommand(writeCommand(root, {QStringLiteral("push"), remote,
                                            *recordCommit + QLatin1Char(':') + QString(Coordination::kRewritesRef) + *recordId}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), Coordination::rewritesCopy(remote) + *recordId, *recordCommit}));
        self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                            QStringLiteral("gitease.rewriteapplied"), *recordId}));
    });
    addForgetOldRewritesSteps(*operation, root);
    addReleaseLockSteps(*operation, root, lockCommit);
    operation->addAction([this, snapshot, oldTip, onDone](ScriptedGitOperation &self) {
        if (onDone)
            onDone(*oldTip, snapshot.id);
        addStatusSteps(self);
    });
    return enqueue(operation);
}

// Sync puts this person's snapshots after the online ones; this is the other way round, for when
// this copy is the one to trust (docs/03, Advanced mode). With `keepOnlineSnapshots` the snapshots
// only the online copy has are made again after this copy's (`cherry-pick`, called off whole when
// one clashes); without, they leave the version. Either way the online tip is kept under
// `refs/gitease/before-overwrite/` first and the order is the one of every online rewrite
// (docs/13): checks, lock, change here, record, upload with --force-with-lease, record, lock back.
GitOperation *GitService::overwriteOnlineVersion(bool keepOnlineSnapshots, const QString &reason)
{
    const QString description = L(keepOnlineSnapshots ? QStringLiteral("operation.syncingMineFirst") : QStringLiteral("operation.replacingOnline"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot() || !status.hasOnlineCopy())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_notOnlineYet"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeOverwritingOnline"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    const QString copy = localBranch(version);
    const QString remote = server();
    auto lockCommit = std::make_shared<QString>();
    auto name = std::make_shared<QString>();
    auto tips = std::make_shared<std::pair<QString, QString>>(); // this copy, the online one
    auto recordCommit = std::make_shared<QString>();
    auto recordId = std::make_shared<QString>();
    operation->setCancelCleanup([this, root, version, lockCommit](ScriptedGitOperation &self) {
        self.addCommand(writeCommand(root, {QStringLiteral("cherry-pick"), QStringLiteral("--abort")}), [](ScriptedGitOperation &, const GitResult &) {});
        addAutoBringBackSteps(self, root, version, true);
        addReleaseLockSteps(self, root, lockCommit);
    });

    addIdentityCheckSteps(*operation, root);
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                          [name](ScriptedGitOperation &, const GitResult &result) { *name = firstLine(result.standardOutput); });
    addFetchRefspecSteps(*operation, root);
    const GitCommand fetch = writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), remote});
    operation->addCommand(fetch, [fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(GitErrorTranslator::translate(fetch, result));
    });
    operation->addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("HEAD"), onlineRef(version)}, root},
                          [tips](ScriptedGitOperation &self, const GitResult &result) {
                              const QStringList lines = QString::fromLatin1(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                              if (!result.succeeded() || lines.size() != 2) {
                                  self.failWith(blocked(QStringLiteral("guard_nothingOnlineToOverwrite")));
                                  return;
                              }
                              *tips = {lines.at(0), lines.at(1)};
                          });
    // Nothing online that this copy lacks: an ordinary Sync does it without overwriting anything.
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), onlineRef(version), QStringLiteral("HEAD")}, root},
                          [](ScriptedGitOperation &self, const GitResult &result) {
                              if (result.succeeded())
                                  self.failWith(blocked(QStringLiteral("guard_nothingOnlineToOverwrite")));
                          });
    const QString onlineOnly = QStringLiteral("HEAD..") + onlineRef(version);
    if (keepOnlineSnapshots) {
        const GitCommand merges{{QStringLiteral("rev-list"), QStringLiteral("--min-parents=2"), onlineOnly}, root};
        operation->addCommand(merges, [merges](ScriptedGitOperation &self, const GitResult &result) {
            if (succeededOrFail(self, merges, result) && !result.standardOutput.trimmed().isEmpty())
                self.failWith(blocked(QStringLiteral("guard_mineFirstAcrossBringIn")));
        });
    }

    addTakeLockSteps(*operation, root, version, reason, name, lockCommit);
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("sync"), version);

    operation->addAction([this, root, version, onlineOnly, keepOnlineSnapshots, tips, lockCommit](ScriptedGitOperation &self) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                            QStringLiteral("refs/gitease/before-overwrite/%1-%2").arg(stamp, version), tips->second}));
        if (!keepOnlineSnapshots)
            return;
        const GitCommand again = writeCommand(root, {QStringLiteral("cherry-pick"), QStringLiteral("--allow-empty"),
                                                     QStringLiteral("--keep-redundant-commits"), onlineOnly});
        self.addCommand(again, [this, root, version, lockCommit](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            step.addCommand(writeCommand(root, {QStringLiteral("cherry-pick"), QStringLiteral("--abort")}), [](ScriptedGitOperation &, const GitResult &) {});
            addAutoBringBackSteps(step, root, version, true);
            addReleaseLockSteps(step, root, lockCommit);
            addStatusSteps(step);
            step.addAction([](ScriptedGitOperation &last) { last.failWith(blocked(QStringLiteral("guard_mineFirstClashes"))); });
        });
    });

    auto newTip = std::make_shared<QString>();
    const GitCommand head{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("HEAD")}, root};
    operation->addCommand(head, [head, newTip](ScriptedGitOperation &self, const GitResult &result) {
        if (succeededOrFail(self, head, result))
            *newTip = firstLine(result.standardOutput);
    });
    operation->addAction([this, root, version, tips, newTip, name, recordCommit, recordId](ScriptedGitOperation &self) {
        RewriteRecord record;
        record.at = QDateTime::currentDateTimeUtc();
        record.id = record.at.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + QLatin1Char('-') + newTip->left(8);
        record.version = version;
        record.oldTip = tips->second;
        record.newTip = *newTip;
        record.byName = *name;
        *recordId = record.id;
        addRecordCommitSteps(self, root, QStringLiteral("rewrite.json"), Coordination::serializeRewrite(record),
                             QStringLiteral("GitEase rewrite record"), recordCommit);
    });

    operation->addAction([this, root, remote, version, copy, tips, lockCommit](ScriptedGitOperation &self) {
        const GitCommand upload = writeCommand(root, {QStringLiteral("push"),
                                                      QStringLiteral("--force-with-lease=refs/heads/") + version + QLatin1Char(':') + tips->second,
                                                      remote,
                                                      QStringLiteral("refs/heads/") + copy + QStringLiteral(":refs/heads/") + version});
        self.addCommand(upload, [this, root, version, tips, lockCommit](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            step.addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), tips->first}),
                            [](ScriptedGitOperation &, const GitResult &) {});
            addAutoBringBackSteps(step, root, version, true);
            addReleaseLockSteps(step, root, lockCommit);
            addStatusSteps(step);
            step.addAction([](ScriptedGitOperation &last) { last.failWith(blocked(QStringLiteral("guard_overwriteOnlineRejected"))); });
        });
    });

    operation->addAction([root, remote, recordCommit, recordId](ScriptedGitOperation &self) {
        self.addCommand(writeCommand(root, {QStringLiteral("push"), remote,
                                            *recordCommit + QLatin1Char(':') + QString(Coordination::kRewritesRef) + *recordId}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), Coordination::rewritesCopy(remote) + *recordId, *recordCommit}));
        self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                            QStringLiteral("gitease.rewriteapplied"), *recordId}));
    });
    operation->addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--quiet"), remote}), [](ScriptedGitOperation &, const GitResult &) {});
    addForgetOldRewritesSteps(*operation, root);
    addReleaseLockSteps(*operation, root, lockCommit);
    addAutoBringBackSteps(*operation, root, version, true);
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
