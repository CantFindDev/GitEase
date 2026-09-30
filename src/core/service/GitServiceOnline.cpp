#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: downloading projects, publishing them and syncing with the online copy.
//
// Sync never overwrites anyone: it downloads first, then puts your not-yet-uploaded snapshots after the
// new ones ("replay"; nothing already online is rewritten) and only then uploads. If the upload is
// rejected because someone uploaded in the meantime, it does all of that once more.

#include "core/errors/UserFacingError.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

const QString kRemote = QStringLiteral("origin");

QString remoteRef(const QString &version)
{
    return QStringLiteral("refs/remotes/origin/") + version;
}

GitCommand progressCommand(const QString &root, QStringList arguments)
{
    GitCommand command = writeCommand(root, std::move(arguments));
    command.reportProgress = true;
    return command;
}

bool hasUnmergedFiles(const GitResult &result)
{
    return result.succeeded() && !result.standardOutput.isEmpty();
}

GitCommand unmergedFilesCommand(const QString &root)
{
    return GitCommand{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
}

} // namespace

// ---- Downloading ----

GitOperation *GitService::cloneProject(const QString &url, const QString &folder)
{
    const QString description = L(QStringLiteral("operation.downloadingProject"));
    const QFileInfo target(folder);
    if (target.exists() && (!target.isDir() || !QDir(folder).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_downloadFolderNotEmpty"))));
    }
    auto *operation = newOperation(description);
    const QString parent = target.absolutePath();
    operation->addAction([parent](ScriptedGitOperation &self) {
        if (!QDir().mkpath(parent)) {
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
        }
    });
    operation->addCommand(progressCommand(parent, {QStringLiteral("clone"), QStringLiteral("--progress"), QStringLiteral("--"),
                                                   url, target.absoluteFilePath()}));
    return enqueue(operation);
}

// ---- Publishing ----

GitOperation *GitService::publishProject(const QString &url)
{
    const QString description = L(QStringLiteral("operation.publishingProject"));
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforePublishing"))));
    }
    if (status.hasOnlineCopy()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_alreadyOnline"), {{QStringLiteral("address"), status.remoteUrl}})));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    operation->addCommand(writeCommand(root, {QStringLiteral("remote"), QStringLiteral("add"), kRemote, url}));
    addSetConfigSteps(*operation, root, QStringLiteral("syncpending"), version);
    addPushSteps(*operation, root, version, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Checking and syncing ----

GitOperation *GitService::checkOnline()
{
    auto *operation = newOperation(L(QStringLiteral("operation.checkingOnline")));
    operation->addAction([this](ScriptedGitOperation &self) {
        if (!m_state->isOpen() || !m_state->status().hasOnlineCopy() || m_state->status().needsDecisions()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        self.addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), kRemote}));
        addStatusSteps(self);
    });
    return enqueue(operation);
}

GitOperation *GitService::sync()
{
    const QString description = L(QStringLiteral("operation.syncing"));
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeSyncing"))));
    }
    if (!status.hasOnlineCopy()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_notOnlineYet"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = status.versionName;
    // Stopped half-way, the work put aside comes back and the sync is no longer pending.
    operation->setCancelCleanup([this, root, version](ScriptedGitOperation &self) {
        addFinishSyncSteps(self, root, version);
        addStatusSteps(self);
    });
    // Unsaved work would be in the way of the incoming changes; it comes back at the end.
    operation->addStage(QStringLiteral("preparing"));
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("sync"), version);
    addSetConfigSteps(*operation, root, QStringLiteral("syncpending"), version);
    addSyncSteps(*operation, root, version, true);
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry)
{
    const GitCommand fetch = progressCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--progress"), kRemote});
    operation.addStage(mayRetry ? QStringLiteral("checking") : QStringLiteral("retrying"));
    operation.addCommand(fetch, [this, root, version, fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            addStopSyncSteps(self, root, version, GitErrorTranslator::translate(fetch, result));
    });

    auto onlineTip = std::make_shared<QString>();
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), remoteRef(version)}, root},
                         [onlineTip](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *onlineTip = firstLine(result.standardOutput);
                         });

    operation.addAction([this, root, version, mayRetry, onlineTip](ScriptedGitOperation &self) {
        if (onlineTip->isEmpty()) {
            addPushSteps(self, root, version, mayRetry); // this version isn't online yet
            return;
        }
        // Remember which online version this one belongs to, so the status shows "N new / N to upload".
        self.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("--set-upstream-to=origin/") + version, version}),
                        [](ScriptedGitOperation &, const GitResult &) {});

        auto counts = std::make_shared<std::pair<int, int>>(0, 0); // mine only, online only
        const GitCommand count{{QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"),
                                QStringLiteral("HEAD...") + remoteRef(version)}, root};
        self.addCommand(count, [counts, count](ScriptedGitOperation &step, const GitResult &result) {
            const QStringList parts = QString::fromLatin1(result.standardOutput).simplified().split(QLatin1Char(' '));
            if (!result.succeeded() || parts.size() != 2) {
                step.failWith(GitErrorTranslator::unexpectedOutput(count, result));
                return;
            }
            *counts = {parts[0].toInt(), parts[1].toInt()};
        });

        self.addAction([this, root, version, mayRetry, counts](ScriptedGitOperation &step) {
            const auto [mine, online] = *counts;
            if (online == 0) {
                if (mine > 0)
                    addPushSteps(step, root, version, mayRetry);
                else
                    addFinishSyncSteps(step, root, version);
                return;
            }
            step.addStage(QStringLiteral("getting"), online);
            if (mine == 0) {
                // Only others saved snapshots: move ahead to them.
                const GitCommand forward = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--ff-only"), remoteRef(version)});
                step.addCommand(forward, [this, root, version, forward](ScriptedGitOperation &next, const GitResult &result) {
                    if (result.succeeded())
                        addFinishSyncSteps(next, root, version);
                    else
                        addStopSyncSteps(next, root, version, GitErrorTranslator::translate(forward, result));
                });
                return;
            }
            addIntegrateSteps(step, root, version, mayRetry);
        });
    });
}

void GitService::addIntegrateSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry)
{
    // Both sides saved snapshots. Keep a pointer to exactly what was there before, just in case.
    addIdentityCheckSteps(operation, root);
    const QString backupRef = QStringLiteral("refs/gitease/before-sync/%1-%2")
                                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")), version);
    operation.addCommand(writeCommand(root, {QStringLiteral("update-ref"), backupRef, QStringLiteral("HEAD")}));

    auto merges = std::make_shared<int>(0);
    operation.addCommand(GitCommand{{QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("--count"),
                                     remoteRef(version) + QStringLiteral("..HEAD")}, root},
                         [merges](ScriptedGitOperation &, const GitResult &result) {
                             *merges = result.succeeded() ? QString::fromLatin1(result.standardOutput).trimmed().toInt() : 1;
                         });

    operation.addAction([this, root, version, mayRetry, merges](ScriptedGitOperation &self) {
        GitCommand integrate;
        if (*merges == 0) {
            // Replay: your unpublished snapshots go after the new ones, one by one. No extra snapshot.
            integrate = writeCommand(root, {QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"),
                                            QStringLiteral("-c"), QStringLiteral("rebase.updateRefs=false"),
                                            QStringLiteral("rebase"), remoteRef(version)});
        } else {
            // Unpublished snapshots that themselves brought versions together can't be replayed safely.
            integrate = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--no-edit"), QStringLiteral("-m"),
                                            L(QStringLiteral("snapshotMessage.broughtInOnline")), remoteRef(version)});
            integrate.extraEnvironment.insert(QStringLiteral("GIT_MERGE_AUTOEDIT"), QStringLiteral("no"));
        }
        const bool replay = *merges == 0;
        self.addCommand(integrate, [this, root, version, mayRetry, integrate, replay](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded()) {
                addPushSteps(step, root, version, mayRetry);
                return;
            }
            step.addCommand(unmergedFilesCommand(root), [this, root, version, integrate, result, replay](ScriptedGitOperation &next,
                                                                                                        const GitResult &list) {
                if (hasUnmergedFiles(list))
                    return; // two people changed the same files: the user decides, then Finish continues the sync
                next.addCommand(writeCommand(root, {replay ? QStringLiteral("rebase") : QStringLiteral("merge"), QStringLiteral("--abort")}),
                                [](ScriptedGitOperation &, const GitResult &) {});
                addStopSyncSteps(next, root, version, GitErrorTranslator::translate(integrate, result));
            });
        });
    });
}

void GitService::addPushSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry)
{
    const QString refspec = QStringLiteral("refs/heads/%1:refs/heads/%1").arg(version);
    const GitCommand push = progressCommand(root, {QStringLiteral("push"), QStringLiteral("--progress"), QStringLiteral("-u"), kRemote, refspec});
    operation.addStage(QStringLiteral("uploading"));
    operation.addCommand(push, [this, root, version, mayRetry, push](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded()) {
            addFinishSyncSteps(self, root, version);
            return;
        }
        const UserFacingError error = GitErrorTranslator::translate(push, result);
        if (error.kind == UserFacingError::Kind::PushRejected && mayRetry) {
            addSyncSteps(self, root, version, false); // someone uploaded meanwhile: get theirs first, once more
            return;
        }
        addStopSyncSteps(self, root, version, error);
    });
}

void GitService::addFinishSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version)
{
    operation.addStage(QStringLiteral("finishing"));
    addUnsetConfigSteps(operation, root, QStringLiteral("syncpending"));
    addAutoBringBackSteps(operation, root, version, true);
}

void GitService::addStopSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                  const UserFacingError &error)
{
    addFinishSyncSteps(operation, root, version);
    addStatusSteps(operation);
    operation.addAction([error](ScriptedGitOperation &self) { self.failWith(error); });
}

// Called by finishDecisions() / cancelDecisions() while a sync waits for decisions.
void GitService::addContinueReplaySteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                        bool syncPending)
{
    addIdentityCheckSteps(operation, root);
    GitCommand next = writeCommand(root, {QStringLiteral("rebase"), QStringLiteral("--continue")});
    operation.addCommand(next, [this, root, version, syncPending, next](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded()) {
            if (syncPending)
                addPushSteps(self, root, version, true);
            return;
        }
        self.addCommand(unmergedFilesCommand(root), [this, root, version, syncPending, next, result](ScriptedGitOperation &step,
                                                                                                   const GitResult &list) {
            if (hasUnmergedFiles(list))
                return; // the next replayed snapshot also changed files both sides changed
            const QString output = QString::fromUtf8(result.standardOutput) + result.standardError;
            if (output.contains(QLatin1StringView("nothing to commit")) || output.contains(QLatin1StringView("No changes"))) {
                // The decisions made this snapshot identical to what's online already: leave it out.
                const GitCommand skip = writeCommand(root, {QStringLiteral("rebase"), QStringLiteral("--skip")});
                step.addCommand(skip, [this, root, version, syncPending, skip](ScriptedGitOperation &last, const GitResult &skipped) {
                    if (skipped.succeeded()) {
                        if (syncPending)
                            addPushSteps(last, root, version, true);
                        return;
                    }
                    last.addCommand(unmergedFilesCommand(root), [skip, skipped](ScriptedGitOperation &op, const GitResult &list2) {
                        if (!hasUnmergedFiles(list2))
                            op.failWith(skip, skipped);
                    });
                });
                return;
            }
            step.failWith(next, result);
        });
    });
}

} // namespace gitease::core
