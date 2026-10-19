#include "core/service/GitService.h"
// GitService: each person's own copy of every version (docs/03): which copy is whose, and adopting
// the plain branches a project had before GitEase kept copies.

#include "core/model/PersonalVersions.h"
#include "core/model/Servers.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDir>
#include <QFileInfo>

#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

QString GitService::copiesServer() const
{
    return server() == m_state->firstServer() ? QString() : server();
}

QString GitService::localBranch(const QString &version) const
{
    return PersonalVersions::localBranch(m_state->personalId(), version, copiesServer());
}

QString GitService::versionOfBranch(const QString &branch) const
{
    return PersonalVersions::versionOf(m_state->personalId(), branch, copiesServer());
}

// Also reads which server this computer syncs with. Adoption is skipped while git is in the middle of bringing in or replaying, because renaming the
// branch git is working on would confuse it; the next opening adopts it instead. On Windows the project
// also gets core.longpaths, since Windows refuses paths over 260 characters otherwise (GE-201).
void GitService::addPersonalVersionSteps(ScriptedGitOperation &operation, const QString &root)
{
    operation.addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->localFolder().isEmpty())
            return; // not a project: the status that follows says so
#ifdef Q_OS_WIN
        self.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"), QStringLiteral("core.longpaths")}, root},
                        [root](ScriptedGitOperation &step, const GitResult &result) {
                            if (!result.succeeded())
                                step.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("core.longpaths"), QStringLiteral("true")}),
                                                [](ScriptedGitOperation &, const GitResult &) {});
                        });
#endif
        // Changed files must show every change: nothing may be hidden from it by skip-worktree or assume-unchanged.
        SafetyPoints::addRevealHiddenFilesSteps(self, root);
        // Which server this computer syncs with (docs/14): only remotes with an address count, and one
        // that is no longer there means the first server, which is origin or else the first remote listed.
        auto chosen = std::make_shared<QString>();
        self.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"), QStringLiteral("gitease.server")}, root},
                        [chosen](ScriptedGitOperation &, const GitResult &result) {
                            if (result.succeeded())
                                *chosen = firstLine(result.standardOutput);
                        });
        const GitCommand urls{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-regexp"), QStringLiteral("^remote\\..*\\.url$")}, root};
        self.addCommand(urls, [this, chosen](ScriptedGitOperation &, const GitResult &result) {
            const QStringList remotes = Servers::remotesWithAddress(result.succeeded() ? QString::fromUtf8(result.standardOutput) : QString());
            m_state->setFirstServer(Servers::firstServer(remotes));
            m_state->setServer(Servers::inUse(remotes, *chosen));
        });
        // A remote GitEase gave only its own fetch rules, with no address, makes every `git fetch --all` fail.
        const GitCommand remoteConfig{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-regexp"), QStringLiteral("^remote\\.")}, root};
        self.addCommand(remoteConfig, [root](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded())
                return;
            for (const QString &remote : Servers::abandonedRemotes(QString::fromUtf8(result.standardOutput)))
                step.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--remove-section"),
                                                    QStringLiteral("remote.") + remote}),
                                [](ScriptedGitOperation &, const GitResult &) {});
        });

        auto id = std::make_shared<QString>();
        self.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"),
                                         QStringLiteral("gitease.personalid")},
                                        root},
                             [id](ScriptedGitOperation &, const GitResult &result) {
                                 if (result.succeeded())
                                     *id = firstLine(result.standardOutput);
                             });
        self.addAction([this, root, id](ScriptedGitOperation &pick) {
            if (!id->isEmpty()) {
                m_state->setPersonalId(*id);
                return;
            }
            pick.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                            [this, root, id](ScriptedGitOperation &step, const GitResult &result) {
                                *id = PersonalVersions::idFor(result.succeeded() ? firstLine(result.standardOutput) : QString());
                                step.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"),
                                                                    QStringLiteral("gitease.personalid"), *id}));
                                step.addAction([this, id](ScriptedGitOperation &) { m_state->setPersonalId(*id); });
                            });
        });

        auto busy = std::make_shared<bool>(false);
        self.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), QStringLiteral("MERGE_HEAD")}, root},
                             [busy](ScriptedGitOperation &, const GitResult &result) { *busy = *busy || result.succeeded(); });
        self.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("--git-path"), QStringLiteral("rebase-merge")}, root},
                             [root, busy](ScriptedGitOperation &, const GitResult &result) {
                                 if (result.succeeded()) {
                                     const QString folder = QDir(root).absoluteFilePath(firstLine(result.standardOutput));
                                     *busy = *busy || QFileInfo(folder).isDir();
                                 }
                             });

        const GitCommand branches{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:short)"), QStringLiteral("refs/heads")}, root};
        self.addCommand(branches, [this, root, id, busy](ScriptedGitOperation &adopting, const GitResult &result) {
            if (*busy || !result.succeeded() || id->isEmpty())
                return;
            const QStringList all = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QStringList adopt = PersonalVersions::toAdopt(*id, all);
            for (const QString &branch : adopt) {
                adopting.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-m"), branch,
                                                    PersonalVersions::localBranch(*id, branch)}),
                                [](ScriptedGitOperation &, const GitResult &) {});
            }
            if (!adopt.isEmpty())
                adopting.addAction([this, adopt](ScriptedGitOperation &) { m_state->setAdoptedVersions(adopt); });
            addFoldFirstServerCopySteps(adopting, root, *id, all);

            const GitCommand head{{QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("HEAD")}, root};
            adopting.addCommand(head, [root, id, all](ScriptedGitOperation &step, const GitResult &answer) {
                const QString ref = firstLine(answer.standardOutput);
                if (!answer.succeeded() || !ref.startsWith(QLatin1StringView("refs/heads/")))
                    return;
                const QString branch = ref.mid(QStringLiteral("refs/heads/").size());
                if (PersonalVersions::isPersonal(branch) || all.contains(branch))
                    return;
                step.addCommand(writeCommand(root, {QStringLiteral("symbolic-ref"), QStringLiteral("HEAD"),
                                                    QStringLiteral("refs/heads/") + PersonalVersions::localBranch(*id, branch)}));
            });
        });
    });
}

// Copies named `gitease/<id>@<first server>/` came from a project whose only remote isn't called origin,
// before GitEase treated such a remote as the first server. Each one takes the plain name when that is
// free or only behind it; a plain copy with snapshots of its own is left as it is, so nothing is lost.
void GitService::addFoldFirstServerCopySteps(ScriptedGitOperation &operation, const QString &root, const QString &id, const QStringList &branches)
{
    const QString first = m_state->firstServer();
    if (first == PersonalVersions::kFirstServer)
        return;
    const QString named = PersonalVersions::prefix(id, first);
    for (const QString &branch : branches) {
        if (!branch.startsWith(named))
            continue;
        const QString plain = PersonalVersions::localBranch(id, branch.mid(named.size()));
        if (!branches.contains(plain)) {
            operation.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-m"), branch, plain}),
                                 [](ScriptedGitOperation &, const GitResult &) {});
            continue;
        }
        const GitCommand behind{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), QStringLiteral("refs/heads/") + plain,
                                  QStringLiteral("refs/heads/") + branch}, root};
        operation.addCommand(behind, [root, branch, plain](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded())
                step.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-M"), branch, plain}),
                                [](ScriptedGitOperation &, const GitResult &) {});
        });
    }
}

void GitService::addAdoptPlainVersionSteps(ScriptedGitOperation &operation, const QString &root, const QString &version)
{
    // Plain branches belong to the first server; another server's copies are never adopted from them.
    if (PersonalVersions::isPersonal(version) || m_state->personalId().isEmpty() || server() != m_state->firstServer())
        return;
    const QString copy = localBranch(version);
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     QStringLiteral("refs/heads/") + copy},
                                    root},
                         [root, version, copy](ScriptedGitOperation &self, const GitResult &result) {
                             if (result.succeeded())
                                 return;
                             const GitCommand plain{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                                     QStringLiteral("refs/heads/") + version},
                                                    root};
                             self.addCommand(plain, [root, version, copy](ScriptedGitOperation &step, const GitResult &answer) {
                                 if (answer.succeeded())
                                     step.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-m"), version, copy}));
                             });
                         });
}

} // namespace gitease::core
