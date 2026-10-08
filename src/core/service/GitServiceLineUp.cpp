#include "core/service/GitService.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/model/LineUp.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QSet>

#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

GitOperation *GitService::lineUpVersions(const QStringList &versions, bool upload)
{
    const QString description = L(QStringLiteral("operation.liningUp"));
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting() || status.versionName.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeLiningUp"))));
    const QString current = status.versionName;
    QStringList others;
    for (const QString &version : versions) {
        if (!version.isEmpty() && version != current && !others.contains(version))
            others.append(version);
    }
    if (others.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_lineUpNeedsAnother"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool online = status.hasOnlineCopy();
    const QString remote = online ? server() : QString();

    // The latest of every version first, so they are lined up with what everyone has.
    if (online) {
        GitCommand fetch = writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--progress"), remote});
        fetch.reportProgress = true;
        operation->addCommand(fetch);
    }

    // Joining versions makes snapshots, which need a name; asked before anything moves.
    addIdentityCheckSteps(*operation, root);

    // A version only made with another tool becomes this person's copy first, like bringing it in does.
    for (const QString &version : std::as_const(others))
        addAdoptPlainVersionSteps(*operation, root, version);

    auto plan = std::make_shared<LineUpPlan>();
    const GitCommand refs{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads"),
                           QStringLiteral("refs/remotes")}, root};
    operation->addCommand(refs, [this, plan, others, current, remote, upload, online](ScriptedGitOperation &, const GitResult &result) {
        QSet<QString> there;
        for (const QString &line : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            there.insert(line.trimmed());
        *plan = planLineUp(others, current, there, [this](const QString &version) { return localBranch(version); }, remote,
                           upload && online);
    });

    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("line-up"), current);
    addLineUpNextSteps(*operation, root, current, plan);
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addLineUpNextSteps(ScriptedGitOperation &operation, const QString &root, const QString &current,
                                    std::shared_ptr<LineUpPlan> plan)
{
    operation.addAction([this, root, current, plan](ScriptedGitOperation &step) {
        if (plan->refs.isEmpty()) {
            addUnsetConfigSteps(step, root, QStringLiteral("lineuppending"));
            addLineUpDoneSteps(step, root, current, *plan);
            return;
        }
        const QString ref = plan->refs.takeFirst();
        const QString name = plan->names.takeFirst();
        // What is left is written down first, so Finish knows how to carry on if this one needs decisions.
        addSetConfigSteps(step, root, QStringLiteral("lineuppending"), plan->toText());
        auto shown = std::make_shared<QString>(name);
        auto message = std::make_shared<QString>(
            name == current ? L(QStringLiteral("snapshotMessage.broughtInOnline"))
                            : L(QStringLiteral("snapshotMessage.broughtInVersion"), {{QStringLiteral("version"), name}}));
        auto waiting = std::make_shared<bool>(false);
        addBringInRefSteps(step, root, ref, shown, message, current, waiting);
        step.addAction([this, root, current, plan, waiting](ScriptedGitOperation &next) {
            if (!*waiting)
                addLineUpNextSteps(next, root, current, plan);
        });
    });
}

void GitService::addLineUpDoneSteps(ScriptedGitOperation &operation, const QString &root, const QString &current,
                                    const LineUpPlan &plan)
{
    // Everything is in the current version now: every other version moves ahead to the same snapshot.
    auto head = std::make_shared<QString>();
    const GitCommand where{{QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, root};
    operation.addCommand(where, [head, where](ScriptedGitOperation &self, const GitResult &result) {
        *head = firstLine(result.standardOutput);
        if (!result.succeeded() || head->isEmpty())
            self.failWith(where, result);
    });
    const QString remote = plan.upload ? server() : QString();
    for (const QString &version : plan.versions) {
        if (version == current)
            continue;
        const QString branch = QStringLiteral("refs/heads/") + localBranch(version);
        const GitCommand tip{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), branch}, root};
        operation.addCommand(tip, [root, branch, head](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded())
                return; // only online: the upload below moves it there
            const QString was = firstLine(result.standardOutput);
            // Only ever forward, and only from where it was a moment ago.
            self.addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), was, *head}, root},
                            [root, branch, head, was](ScriptedGitOperation &next, const GitResult &ancestor) {
                                if (ancestor.succeeded() && was != *head)
                                    next.addCommand(writeCommand(root, {QStringLiteral("update-ref"), branch, *head, was}));
                            });
        });
    }

    if (plan.upload && !remote.isEmpty()) {
        const QStringList versions = plan.versions;
        operation.addAction([this, root, current, versions, remote, head](ScriptedGitOperation &self) {
            // All together or none (never forced): someone who uploaded meanwhile is never overwritten.
            QStringList arguments{QStringLiteral("push"), QStringLiteral("--progress"), QStringLiteral("--atomic"), remote};
            for (const QString &version : versions)
                arguments << *head + QStringLiteral(":refs/heads/") + version;
            GitCommand push = writeCommand(root, arguments);
            push.reportProgress = true;
            self.addCommand(push, [this, root, current, push](ScriptedGitOperation &next, const GitResult &result) {
                if (result.succeeded()) {
                    next.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("--set-upstream-to"),
                                                        server() + QLatin1Char('/') + current}),
                                    [](ScriptedGitOperation &, const GitResult &) {});
                    addShareSteps(next, root); // notes, tags and settings; never fails this
                    return;
                }
                // Lined up on this computer all the same; Sync uploads them one by one later.
                const UserFacingError error = GitErrorTranslator::translate(push, result);
                addAutoBringBackSteps(next, root, current, true);
                addStatusSteps(next);
                next.addAction([error](ScriptedGitOperation &last) { last.failWith(error); });
            });
        });
    }
    addAutoBringBackSteps(operation, root, current, true);
}

} // namespace gitease::core
