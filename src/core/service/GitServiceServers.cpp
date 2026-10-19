#include "core/service/GitService.h"
// GitService: a project on several servers, each its own team (docs/14). This computer syncs with one
// of them (`gitease.server`); each server's versions are its own copies (PersonalVersions), so two
// teams' work only meets when someone brings one into the other.

#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/model/Coordination.h"
#include "core/model/PersonalVersions.h"
#include "core/model/Servers.h"
#include "core/parsing/LogParser.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

void GitService::addLoadServersSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QList<ServerInfo>> servers)
{
    auto urls = std::make_shared<QString>();
    auto labels = std::make_shared<QString>();
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-regexp"),
                                     QStringLiteral("^remote\\..*\\.url$")},
                                    root},
                         [urls](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *urls = QString::fromUtf8(result.standardOutput);
                         });
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-regexp"),
                                     QStringLiteral("^gitease-server\\.")},
                                    root},
                         [labels](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *labels = QString::fromUtf8(result.standardOutput);
                         });
    operation.addAction([this, root, urls, labels, servers](ScriptedGitOperation &self) {
        *servers = Servers::parse(*urls, *labels, server());
        for (qsizetype i = 0; i < servers->size(); ++i) {
            (*servers)[i].first = servers->at(i).remote == m_state->firstServer();
            self.addCommand(GitCommand{onlineTipArguments(servers->at(i).remote), root}, [servers, i](ScriptedGitOperation &, const GitResult &result) {
                for (const VersionTip &tip : parseVersionTips(result.standardOutput)) {
                    if (tip.name != QLatin1StringView("HEAD"))
                        (*servers)[i].versions.append(tip.name);
                }
            });
        }
    });
}

GitOperation *GitService::loadServers(std::function<void(const QList<ServerInfo> &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingServers")));
    auto servers = std::make_shared<QList<ServerInfo>>();
    if (m_state->isOpen())
        addLoadServersSteps(*operation, m_state->root(), servers);
    operation->addAction([servers, onResult](ScriptedGitOperation &) { onResult(*servers); });
    return enqueue(operation);
}

GitOperation *GitService::addServer(const QString &url, const QString &label, std::function<void(const QString &remote)> onAdded)
{
    const QString description = L(QStringLiteral("operation.addingServer"));
    if (url.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_serverNeedsAddress"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto servers = std::make_shared<QList<ServerInfo>>();
    addLoadServersSteps(*operation, root, servers);
    operation->addAction([root, url, label, servers, onAdded](ScriptedGitOperation &self) {
        QStringList taken;
        for (const ServerInfo &known : std::as_const(*servers)) {
            if (known.url.compare(url.trimmed(), Qt::CaseInsensitive) == 0) {
                self.failWith(blocked(QStringLiteral("guard_serverAlreadyAdded"), {{QStringLiteral("server"), known.label}}));
                return;
            }
            taken.append(known.remote);
        }
        // The first server is "origin", as a download or a publish names it; any other gets a name of its own.
        const QString remote = servers->isEmpty() ? QString(PersonalVersions::kFirstServer) : Servers::remoteNameFor(url, taken);
        self.addCommand(writeCommand(root, {QStringLiteral("remote"), QStringLiteral("add"), remote, url.trimmed()}));
        if (!label.trimmed().isEmpty())
            self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), Servers::labelKey(remote), label.trimmed()}));
        if (onAdded)
            self.addAction([remote, onAdded](ScriptedGitOperation &) { onAdded(remote); });
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::setServerLabel(const QString &remote, const QString &label)
{
    auto *operation = newOperation(L(QStringLiteral("operation.renamingServer")));
    const QString root = m_state->root();
    if (label.trimmed().isEmpty())
        operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--unset"), Servers::labelKey(remote)}),
                              [](ScriptedGitOperation &, const GitResult &) {});
    else
        operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), Servers::labelKey(remote), label.trimmed()}));
    return enqueue(operation);
}

GitOperation *GitService::setServerCopyOnly(const QString &remote, bool copyOnly)
{
    const QString description = L(QStringLiteral("operation.changingServer"));
    if (copyOnly && remote == server())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_serverInUse"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (copyOnly)
        operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), Servers::copyOnlyKey(remote), QStringLiteral("true")}));
    else
        operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--unset"), Servers::copyOnlyKey(remote)}),
                              [](ScriptedGitOperation &, const GitResult &) {});
    return enqueue(operation);
}

// Each copy gets a plain upload of this version: never forced, so a copy someone changed elsewhere is
// left as it was and named in the state's notice. Big files go along (git-lfs's own pre-push).
void GitService::addCopyServersSteps(ScriptedGitOperation &operation, const QString &root, const QString &version)
{
    auto servers = std::make_shared<QList<ServerInfo>>();
    addLoadServersSteps(operation, root, servers);
    operation.addAction([this, root, version, servers](ScriptedGitOperation &self) {
        auto skipped = std::make_shared<QStringList>();
        for (const ServerInfo &copy : std::as_const(*servers)) {
            if (!copy.copyOnly || copy.chosen)
                continue;
            self.addStage(QStringLiteral("copying"));
            const QString refspec = QStringLiteral("refs/heads/%1:refs/heads/%2").arg(localBranch(version), version);
            self.addCommand(writeCommand(root, {QStringLiteral("push"), QStringLiteral("--quiet"), copy.remote, refspec}),
                            [skipped, label = copy.label](ScriptedGitOperation &, const GitResult &result) {
                                if (!result.succeeded())
                                    skipped->append(label);
                            });
        }
        self.addAction([this, skipped](ScriptedGitOperation &) { m_state->setSkippedCopies(*skipped); });
    });
}

GitOperation *GitService::switchServer(const QString &remote)
{
    const QString description = L(QStringLiteral("operation.switchingServer"));
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeSwitchingServer"))));
    // Unsaved work belongs to this server's version; carrying it across would mix the two teams.
    if (!status.shownFiles().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_saveBeforeSwitchingServer"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (remote == server()) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }
    const QString leaving = server();
    const QString version = status.versionName;
    const bool hasSnapshot = status.hasFirstSnapshot();
    operation->addCommand(GitCommand{{QStringLiteral("remote")}, root}, [remote](ScriptedGitOperation &self, const GitResult &result) {
        if (!QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts).contains(remote))
            self.failWith(blocked(QStringLiteral("guard_serverGone")));
    });
    // A backup isn't a team: nothing is ever taken from it.
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"), Servers::copyOnlyKey(remote)}, root},
                          [](ScriptedGitOperation &self, const GitResult &result) {
                              if (result.succeeded() && firstLine(result.standardOutput) == QLatin1StringView("true"))
                                  self.failWith(blocked(QStringLiteral("guard_serverIsCopy")));
                          });
    // Stopped half-way, this computer goes back to the server it was on.
    operation->setCancelCleanup([this, root, leaving](ScriptedGitOperation &self) {
        m_state->setServer(leaving);
        self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("gitease.server"), leaving}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        addStatusSteps(self);
    });
    operation->addAction([this, remote](ScriptedGitOperation &) { m_state->setServer(remote); });
    addFetchRefspecSteps(*operation, root);
    // What the server has now; without a connection, what was last seen of it is used.
    operation->addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), remote}),
                          [](ScriptedGitOperation &, const GitResult &) {});

    struct Target {
        bool haveCopy = false;
        bool online = false;
        QString main;          ///< the version the server opens on
        QStringList versions;  ///< every version the server has
    };
    auto target = std::make_shared<Target>();
    operation->addAction([this, root, version, target](ScriptedGitOperation &self) {
        if (!version.isEmpty()) {
            self.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                        QStringLiteral("refs/heads/") + localBranch(version)},
                                       root},
                            [target](ScriptedGitOperation &, const GitResult &result) { target->haveCopy = result.succeeded(); });
        }
        self.addCommand(GitCommand{onlineTipArguments(server()), root}, [version, target](ScriptedGitOperation &, const GitResult &result) {
            for (const QString &line : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QString name = line.section(QLatin1Char('\0'), 0, 0);
                if (!name.isEmpty() && name != QLatin1StringView("HEAD"))
                    target->versions.append(name);
            }
            target->online = target->versions.contains(version);
        });
        self.addCommand(GitCommand{{QStringLiteral("ls-remote"), QStringLiteral("--symref"), server(), QStringLiteral("HEAD")}, root},
                        [target](ScriptedGitOperation &, const GitResult &result) {
                            const QString line = firstLine(result.standardOutput);
                            const QString prefix = QStringLiteral("ref: refs/heads/");
                            if (result.succeeded() && line.startsWith(prefix))
                                target->main = line.mid(prefix.size()).section(QLatin1Char('\t'), 0, 0);
                        });
    });

    // A move git refuses leaves this computer on the server it was on; `gitease.server` isn't written yet.
    auto moved = [this, leaving](const GitCommand &command) {
        return [this, leaving, command](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                return;
            m_state->setServer(leaving);
            step.failWith(command, result);
        };
    };
    operation->addAction([this, root, remote, version, hasSnapshot, target, moved](ScriptedGitOperation &self) {
        GitCommand move;
        if (target->haveCopy) {
            move = writeCommand(root, {QStringLiteral("switch"), localBranch(version)});
        } else if (target->online) {
            move = writeCommand(root, {QStringLiteral("switch"), QStringLiteral("-c"), localBranch(version), QStringLiteral("--track"),
                                       remote + QLatin1Char('/') + version});
        } else if (!target->versions.isEmpty()) {
            // The server hasn't got this version: open the one it opens on.
            const QString main = target->versions.contains(target->main) ? target->main : target->versions.constFirst();
            self.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                        QStringLiteral("refs/heads/") + localBranch(main)},
                                       root},
                            [root, remote, main, copy = localBranch(main), moved](ScriptedGitOperation &step, const GitResult &result) {
                                const GitCommand open = result.succeeded()
                                    ? writeCommand(root, {QStringLiteral("switch"), copy})
                                    : writeCommand(root, {QStringLiteral("switch"), QStringLiteral("-c"), copy, QStringLiteral("--track"),
                                                          remote + QLatin1Char('/') + main});
                                step.addCommand(open, moved(open));
                            });
            return;
        } else if (hasSnapshot && !version.isEmpty()) {
            // An empty server starts with the version in front; the next Sync uploads it.
            move = writeCommand(root, {QStringLiteral("switch"), QStringLiteral("-c"), localBranch(version)});
        } else {
            return;
        }
        self.addCommand(move, moved(move));
    });
    operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("gitease.server"), remote}));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::removeServer(const QString &remote)
{
    const QString description = L(QStringLiteral("operation.removingServer"));
    if (remote == server())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_serverInUse"))));
    if (remote == m_state->firstServer())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_firstServerStays"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString copies = QStringLiteral("refs/heads/") + PersonalVersions::prefix(m_state->personalId(), remote);
    // A copy with snapshots the server hasn't got would be lost from view: refuse rather than hide it.
    const GitCommand list{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)%00%(objectname)"), copies}, root};
    auto toDelete = std::make_shared<QStringList>();
    operation->addCommand(list, [root, remote, toDelete](ScriptedGitOperation &self, const GitResult &result) {
        for (const QString &line : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QString ref = line.section(QLatin1Char('\0'), 0, 0);
            toDelete->append(ref);
            const GitCommand count{{QStringLiteral("rev-list"), QStringLiteral("--count"), ref, QStringLiteral("--not"),
                                    QStringLiteral("--remotes=") + remote},
                                   root};
            self.addCommand(count, [remote](ScriptedGitOperation &step, const GitResult &answer) {
                if (!answer.succeeded() || firstLine(answer.standardOutput).toInt() > 0)
                    step.failWith(blocked(QStringLiteral("guard_serverHasUnsyncedWork")));
            });
        }
    });
    operation->addAction([root, toDelete](ScriptedGitOperation &self) {
        for (const QString &ref : std::as_const(*toDelete))
            self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), ref}));
    });
    operation->addCommand(writeCommand(root, {QStringLiteral("remote"), QStringLiteral("remove"), remote}));
    operation->addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--remove-section"),
                                              QStringLiteral("gitease-server.") + remote}),
                          [](ScriptedGitOperation &, const GitResult &) {});
    // This computer's copies of the server's team records go too.
    const GitCommand records{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), Coordination::copyRoot(remote)}, root};
    operation->addCommand(records, [root](ScriptedGitOperation &self, const GitResult &result) {
        for (const QString &ref : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), ref}), [](ScriptedGitOperation &, const GitResult &) {});
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
