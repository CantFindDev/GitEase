#include "core/service/GitService.h"
// GitService: each person's own copy of every version (docs/03): which copy is whose, and adopting
// the plain branches a project had before GitEase kept copies.

#include "core/model/PersonalVersions.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDir>
#include <QFileInfo>

#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

QString GitService::localBranch(const QString &version) const
{
    return PersonalVersions::localBranch(m_state->personalId(), version, server());
}

QString GitService::versionOfBranch(const QString &branch) const
{
    return PersonalVersions::versionOf(m_state->personalId(), branch, server());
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
        // Which server this computer syncs with (docs/14); one that is no longer there means origin.
        auto chosen = std::make_shared<QString>();
        self.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get"), QStringLiteral("gitease.server")}, root},
                        [chosen](ScriptedGitOperation &, const GitResult &result) {
                            if (result.succeeded())
                                *chosen = firstLine(result.standardOutput);
                        });
        self.addCommand(GitCommand{{QStringLiteral("remote")}, root}, [this, chosen](ScriptedGitOperation &, const GitResult &result) {
            const QStringList remotes = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            m_state->setServer(result.succeeded() && remotes.contains(*chosen) ? *chosen : QString());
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

void GitService::addAdoptPlainVersionSteps(ScriptedGitOperation &operation, const QString &root, const QString &version)
{
    // Plain branches belong to the first server; another server's copies are never adopted from them.
    if (PersonalVersions::isPersonal(version) || m_state->personalId().isEmpty() || server() != PersonalVersions::kFirstServer)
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
