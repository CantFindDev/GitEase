#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: downloading projects, publishing them and syncing with the online copy.
//
// Sync never overwrites anyone: it downloads first, then puts your not-yet-uploaded snapshots after the
// new ones ("replay"; nothing already online is rewritten) and only then uploads. If the upload is
// rejected because someone uploaded in the meantime, it does all of that once more.

#include "core/errors/UserFacingError.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/model/Coordination.h"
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

QString GitService::server() const
{
    return m_state->server();
}

QString GitService::onlineRef(const QString &version) const
{
    return QStringLiteral("refs/remotes/%1/").arg(server()) + version;
}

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
    operation->addCommand(progressCommand(parent, {
#ifdef Q_OS_WIN
                                                      QStringLiteral("-c"), QStringLiteral("core.longpaths=true"),
#endif
                                                      QStringLiteral("clone"), QStringLiteral("--progress"),
#ifdef Q_OS_WIN
                                                      QStringLiteral("--config"), QStringLiteral("core.longpaths=true"),
#endif
                                                      QStringLiteral("--"),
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
    operation->addCommand(writeCommand(root, {QStringLiteral("remote"), QStringLiteral("add"), server(), url}));
    addSetConfigSteps(*operation, root, QStringLiteral("syncpending"), version);
    addPushSteps(*operation, root, version, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Checking and syncing ----

GitOperation *GitService::checkOnline()
{
    auto *operation = newOperation(L(QStringLiteral("operation.checkingOnline")));
    operation->setBackground(true);
    operation->addAction([this](ScriptedGitOperation &self) {
        if (!m_state->isOpen() || !m_state->status().hasOnlineCopy() || m_state->status().needsDecisions()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        addFetchRefspecSteps(self, root);
        self.addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), server()}));
        addShareSteps(self, root);
        addReadLockSteps(self, root, std::make_shared<LockState>());
        addReadPresenceSteps(self, root);
        addFollowRenamesSteps(self, root);
        addStatusSteps(self);
        self.addAction([this, root](ScriptedGitOperation &next) { addOnlineClashSteps(next, root); });
    });
    return enqueue(operation);
}

void GitService::addOnlineClashSteps(ScriptedGitOperation &operation, const QString &root)
{
    const RepoStatus &status = m_state->status();
    const QString online = onlineRefForCurrentVersion();
    if (online.isEmpty() || status.behindCount == 0) {
        m_state->setOnlineClashes({});
        return;
    }
    QStringList unsaved;
    for (const FileChange &file : status.files)
        unsaved.append(file.path);

    auto base = std::make_shared<QString>();
    auto changedOnline = std::make_shared<QStringList>();
    auto unpublished = std::make_shared<QStringList>();
    const auto quietFailure = [this](ScriptedGitOperation &self) {
        m_state->setOnlineClashes({});
        self.finishEarly();
    };
    const GitCommand mergeBase{{QStringLiteral("merge-base"), QStringLiteral("HEAD"), online}, root};
    operation.addCommand(mergeBase, [base, quietFailure](ScriptedGitOperation &self, const GitResult &result) {
        *base = firstLine(result.standardOutput);
        if (!result.succeeded() || base->isEmpty())
            quietFailure(self);
    });
    operation.addAction([root, online, base, changedOnline, unpublished, quietFailure](ScriptedGitOperation &self) {
        const auto namesInto = [quietFailure](std::shared_ptr<QStringList> into) {
            return [into, quietFailure](ScriptedGitOperation &step, const GitResult &result) {
                if (!result.succeeded()) {
                    quietFailure(step);
                    return;
                }
                for (const QByteArray &part : result.standardOutput.split('\0')) {
                    if (!part.isEmpty())
                        into->append(QString::fromUtf8(part));
                }
            };
        };
        self.addCommand(GitCommand{{QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                                    QStringLiteral("--no-renames"), *base, online},
                                   root},
                        namesInto(changedOnline));
        self.addCommand(GitCommand{{QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                                    QStringLiteral("--no-renames"), *base, QStringLiteral("HEAD")},
                                   root},
                        namesInto(unpublished));
    });
    operation.addAction([this, root, online, base, changedOnline, unpublished, unsaved](ScriptedGitOperation &self) {
        changedOnline->removeIf([](const QString &path) { return isNotePath(path); });
        auto clashes = std::make_shared<QList<OnlineClash>>(findOnlineClashes(*changedOnline, unsaved, *unpublished));
        constexpr qsizetype kNamedAtMost = 20;
        if (clashes->size() > kNamedAtMost)
            clashes->resize(kNamedAtMost);
        for (qsizetype i = 0; i < clashes->size(); ++i) {
            const GitCommand who{{QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an%x00%at"),
                                  *base + QStringLiteral("..") + online, QStringLiteral("--"), clashes->at(i).path},
                                 root};
            self.addCommand(who, [clashes, i](ScriptedGitOperation &, const GitResult &result) {
                const QList<QByteArray> parts = result.standardOutput.trimmed().split('\0');
                if (!result.succeeded() || parts.size() < 2)
                    return;
                (*clashes)[i].person = QString::fromUtf8(parts.at(0));
                (*clashes)[i].when = QDateTime::fromSecsSinceEpoch(parts.at(1).toLongLong());
            });
        }
        self.addAction([this, clashes](ScriptedGitOperation &) { m_state->setOnlineClashes(*clashes); });
    });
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
    auto version = std::make_shared<QString>(status.versionName);
    // Stopped half-way, the work put aside comes back and the sync is no longer pending.
    operation->setCancelCleanup([this, root, version](ScriptedGitOperation &self) {
        addFinishSyncSteps(self, root, *version);
        addStatusSteps(self);
    });
    operation->addStage(QStringLiteral("preparing"));
    // A teammate may have renamed this version (docs/14): follow that first, so everything below works
    // under its new name. A failed look is fine; the sync's own download reports the problem.
    addFetchRefspecSteps(*operation, root);
    operation->addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--quiet"), server(),
                                              QStringLiteral("+") + QString(Coordination::kRenamesRef) + QStringLiteral("*:")
                                                  + Coordination::renamesCopy(server()) + QStringLiteral("*")}),
                          [](ScriptedGitOperation &, const GitResult &) {});
    addFollowRenamesSteps(*operation, root);
    addStatusSteps(*operation);
    operation->addAction([this, root, version](ScriptedGitOperation &self) {
        if (!m_state->status().versionName.isEmpty())
            *version = m_state->status().versionName;
        // Unsaved work would be in the way of the incoming changes; it comes back at the end.
        SafetyPoints::addPutAsideSteps(self, root, QStringLiteral("sync"), *version);
        addSetConfigSteps(self, root, QStringLiteral("syncpending"), *version);
        addSyncSteps(self, root, *version, true);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::uploadVersionAgain()
{
    const RepoStatus &status = m_state->status();
    if (m_state->isOpen() && !status.versionName.isEmpty()) {
        auto *forget = newOperation(L(QStringLiteral("operation.syncing")));
        forget->addCommand(writeCommand(m_state->root(), {QStringLiteral("branch"), QStringLiteral("--unset-upstream"),
                                                          localBranch(status.versionName)}),
                           [](ScriptedGitOperation &, const GitResult &) {});
        enqueue(forget);
    }
    return sync();
}

GitOperation *GitService::loadTidyCandidates(std::function<void(const QStringList &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingVersions")));
    const QString root = m_state->root();
    const QString current = currentVersionForKeeping();
    auto candidates = std::make_shared<QStringList>();
    const GitCommand list{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:short)%00%(objectname)%00%(upstream)"),
                           QStringLiteral("refs/heads")},
                          root};
    operation->addCommand(list, [this, root, current, candidates](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> fields = line.split('\0');
            if (fields.size() < 3 || fields.at(2).trimmed().isEmpty())
                continue;
            const QString version = versionOfBranch(QString::fromUtf8(fields.at(0)));
            if (version.isEmpty() || version == current)
                continue;
            const QString tip = QString::fromLatin1(fields.at(1)).trimmed();
            const GitCommand online{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     QString::fromUtf8(fields.at(2)).trimmed()},
                                    root};
            self.addCommand(online, [candidates, version, tip](ScriptedGitOperation &, const GitResult &answer) {
                if (answer.succeeded() && firstLine(answer.standardOutput) == tip)
                    candidates->append(version);
            });
        }
    });
    operation->addAction([candidates, onResult](ScriptedGitOperation &) { onResult(*candidates); });
    return enqueue(operation);
}

GitOperation *GitService::forgetCopies(const QStringList &versions)
{
    auto *operation = newOperation(L(QStringLiteral("operation.tidyingCopies")));
    const QString root = m_state->root();
    const QString current = currentVersionForKeeping();
    for (const QString &version : versions) {
        if (version == current)
            continue;
        const QString branch = localBranch(version);
        // Only a copy exactly equal to its online version goes; anything else stays.
        const GitCommand compare{{QStringLiteral("rev-parse"), QStringLiteral("refs/heads/") + branch,
                            branch + QStringLiteral("@{upstream}")},
                           root};
        operation->addCommand(compare, [root, branch](ScriptedGitOperation &self, const GitResult &result) {
            const QStringList tips = QString::fromLatin1(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            if (!result.succeeded() || tips.size() != 2 || tips.at(0) != tips.at(1))
                return;
            self.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-D"), branch}),
                            [](ScriptedGitOperation &, const GitResult &) {});
        });
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addSyncSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool mayRetry)
{
    const GitCommand fetch = progressCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--progress"), server()});
    operation.addStage(mayRetry ? QStringLiteral("checking") : QStringLiteral("retrying"));
    addFetchRefspecSteps(operation, root);
    operation.addCommand(fetch, [this, root, version, fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            addStopSyncSteps(self, root, version, GitErrorTranslator::translate(fetch, result));
    });

    addReadLockSteps(operation, root, std::make_shared<LockState>());
    operation.addAction([this, root, version](ScriptedGitOperation &self) {
        if (const std::optional<HistoryLock> &held = m_state->historyLock())
            addStopSyncSteps(self, root, version, blocked(QStringLiteral("guard_historyLocked"), {{QStringLiteral("person"), held->ownerName}}));
    });
    addRepairSteps(operation, root, version, [this, root, version](ScriptedGitOperation &self, const UserFacingError &error) {
        addStopSyncSteps(self, root, version, error);
    });

    auto onlineTip = std::make_shared<QString>();
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), onlineRef(version)}, root},
                         [onlineTip](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *onlineTip = firstLine(result.standardOutput);
                         });

    // Paired with this server's copy before. A pairing with another server (docs/14) doesn't count:
    // this one has simply never had the version.
    auto wasOnline = std::make_shared<bool>(false);
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"),
                                     QStringLiteral("branch.") + localBranch(version) + QStringLiteral(".remote")},
                                    root},
                         [wasOnline, remote = server()](ScriptedGitOperation &, const GitResult &result) {
                             *wasOnline = result.succeeded() && firstLine(result.standardOutput) == remote;
                         });

    operation.addAction([this, root, version, mayRetry, onlineTip, wasOnline](ScriptedGitOperation &self) {
        if (onlineTip->isEmpty() && *wasOnline) {
            // Someone removed it online: uploading it again is the person's choice, never a side effect.
            addStopSyncSteps(self, root, version, blocked(QStringLiteral("guard_versionGoneOnline"), {{QStringLiteral("version"), version}}));
            return;
        }
        if (onlineTip->isEmpty()) {
            addPushSteps(self, root, version, mayRetry); // this version isn't online yet
            return;
        }
        // Remember which online version this one belongs to, so the status shows "N new / N to upload".
        self.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("--set-upstream-to=") + server() + QLatin1Char('/') + version, localBranch(version)}),
                        [](ScriptedGitOperation &, const GitResult &) {});

        auto counts = std::make_shared<std::pair<int, int>>(0, 0); // mine only, online only
        const GitCommand count{{QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"),
                                QStringLiteral("HEAD...") + onlineRef(version)}, root};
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
                    addSyncedSteps(step, root, version);
                return;
            }
            step.addStage(QStringLiteral("getting"), online);
            if (mine == 0) {
                // Only others saved snapshots: move ahead to them.
                const GitCommand forward = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--ff-only"), onlineRef(version)});
                step.addCommand(forward, [this, root, version, forward](ScriptedGitOperation &next, const GitResult &result) {
                    if (result.succeeded())
                        addSyncedSteps(next, root, version);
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
                                     onlineRef(version) + QStringLiteral("..HEAD")}, root},
                         [merges](ScriptedGitOperation &, const GitResult &result) {
                             *merges = result.succeeded() ? QString::fromLatin1(result.standardOutput).trimmed().toInt() : 1;
                         });

    operation.addAction([this, root, version, mayRetry, merges](ScriptedGitOperation &self) {
        GitCommand integrate;
        if (*merges == 0) {
            // Replay: your unpublished snapshots go after the new ones, one by one. No extra snapshot.
            integrate = writeCommand(root, {QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"),
                                            QStringLiteral("-c"), QStringLiteral("rebase.updateRefs=false"),
                                            QStringLiteral("rebase"), onlineRef(version)});
        } else {
            // Unpublished snapshots that themselves brought versions together can't be replayed safely.
            integrate = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--no-edit"), QStringLiteral("-m"),
                                            L(QStringLiteral("snapshotMessage.broughtInOnline")), onlineRef(version)});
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
    const QString refspec = QStringLiteral("refs/heads/%1:refs/heads/%2").arg(localBranch(version), version);
    const GitCommand push = progressCommand(root, {QStringLiteral("push"), QStringLiteral("--progress"), QStringLiteral("-u"), server(), refspec});
    operation.addStage(QStringLiteral("uploading"));
    operation.addCommand(push, [this, root, version, mayRetry, push](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded()) {
            addSyncedSteps(self, root, version);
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

void GitService::addSyncedSteps(ScriptedGitOperation &operation, const QString &root, const QString &version)
{
    addShareSteps(operation, root); // notes, tags and settings (docs/06); never fails the sync
    addCopyServersSteps(operation, root, version);
    addFinishSyncSteps(operation, root, version);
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
            addReplayDoneSteps(self, root, version, syncPending);
            return;
        }
        self.addCommand(unmergedFilesCommand(root), [this, root, version, syncPending, next, result](ScriptedGitOperation &step,
                                                                                                   const GitResult &list) {
            if (hasUnmergedFiles(list))
                return; // the next replayed snapshot also changed files both sides changed
            const GitCommand empty{{QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"), QStringLiteral("HEAD")}, root};
            step.addCommand(empty, [this, root, version, syncPending, next, result](ScriptedGitOperation &probe, const GitResult &answer) {
                if (!answer.succeeded()) {
                    probe.failWith(next, result);
                    return;
                }
                // The decisions made this snapshot identical to what's online already: leave it out.
                const GitCommand skip = writeCommand(root, {QStringLiteral("rebase"), QStringLiteral("--skip")});
                probe.addCommand(skip, [this, root, version, syncPending, skip](ScriptedGitOperation &last, const GitResult &skipped) {
                    if (skipped.succeeded()) {
                        addReplayDoneSteps(last, root, version, syncPending);
                        return;
                    }
                    last.addCommand(unmergedFilesCommand(root), [skip, skipped](ScriptedGitOperation &op, const GitResult &list2) {
                        if (!hasUnmergedFiles(list2))
                            op.failWith(skip, skipped);
                    });
                });
            });
        });
    });
}

void GitService::addReplayDoneSteps(ScriptedGitOperation &operation, const QString &root, const QString &version, bool syncPending)
{
    if (syncPending) {
        addPushSteps(operation, root, version, true);
        return;
    }
    if (m_state->status().bringInVersion.isEmpty())
        return; // replaying started outside GitEase: nothing of ours to tidy
    addUnsetConfigSteps(operation, root, QStringLiteral("bringinversion"));
    const LineUpPlan lineUp = LineUpPlan::fromText(m_state->status().lineUpPending);
    if (!lineUp.isEmpty()) {
        addLineUpNextSteps(operation, root, version, std::make_shared<LineUpPlan>(lineUp)); // carry on lining up
        return;
    }
    addAutoBringBackSteps(operation, root, version, true);
}

} // namespace gitease::core
