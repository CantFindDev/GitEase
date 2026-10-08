#include "core/service/GitService.h"

#include "core/actions/Action.h"
#include "core/console/CommandSafety.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/local/SharedRecords.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDate>
#include <QDateTime>
#include <QUuid>

#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

/// What a running action knows: its steps, every value so far, and how the last step went.
struct GitService::ActionRun {
    Action action;
    Actions::Values values;
    QList<CommandSafety::Assessment> shown; ///< each step's risk as the Run window showed it, with the answers in
    bool previousWorked = true;
    std::function<void(const ActionOutput &)> onOutput;
};

GitOperation *GitService::saveAction(const Action &action)
{
    const QString description = L(QStringLiteral("operation.savingAction"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForConsole"))));
    Action saved = action;
    if (saved.id.isEmpty())
        saved.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    // Whoever made it is named on it, so the team knows whom to ask.
    auto files = std::make_shared<SharedFiles>();
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                          [saved, files](ScriptedGitOperation &, const GitResult &result) mutable {
                              if (saved.author.isEmpty())
                                  saved.author = firstLine(result.standardOutput);
                              files->append({Actions::sharedPath(saved.id), Actions::toJson(saved)});
                          });
    addWriteSharedSteps(*operation, root, files, L(QStringLiteral("actions.savedMessage"), {{QStringLiteral("name"), saved.name}}));
    return enqueue(operation);
}

GitOperation *GitService::deleteAction(const QString &id)
{
    const QString description = L(QStringLiteral("operation.deletingAction"));
    if (!m_state->isOpen() || id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForConsole"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    addWriteSharedSteps(*operation, root, {{Actions::sharedPath(id), std::nullopt}}, L(QStringLiteral("actions.deletedMessage")));
    return enqueue(operation);
}

GitOperation *GitService::runAction(const Action &action, const QHash<QString, QString> &answers,
                                    std::function<void(const ActionOutput &)> onOutput)
{
    const QString description = L(QStringLiteral("operation.runningAction"), {{QStringLiteral("name"), action.name}});
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForConsole"))));
    if (m_state->status().needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));
    if (const QList<ActionProblem> problems = Actions::check(action); !problems.isEmpty()) {
        const ActionProblem &first = problems.first();
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_actionNotReady"),
                                                             {{QStringLiteral("problem"), L(QStringLiteral("actions.problem.") + first.key, first.params)}})));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const RepoStatus &status = m_state->status();
    auto run = std::make_shared<ActionRun>();
    run->action = action;
    run->onOutput = std::move(onOutput);

    // The values GitEase knows by itself.
    run->values.insert(QStringLiteral("version"), {status.versionName});
    run->values.insert(QStringLiteral("snapshot"), {status.headCommit});
    run->values.insert(QStringLiteral("today"), {QDate::currentDate().toString(Qt::ISODate)});
    run->values.insert(QStringLiteral("server"), {server()});
    QStringList changed;
    for (const FileChange &file : status.files)
        changed.append(file.path);
    run->values.insert(QStringLiteral("changedFiles"), changed);
    for (const char *key : {"user.name", "user.email"}) {
        const QString name = QLatin1StringView(key) == QLatin1StringView("user.name") ? QStringLiteral("me") : QStringLiteral("email");
        run->values.insert(name, {QString()});
        operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QString::fromLatin1(key)}, root},
                              [run, name](ScriptedGitOperation &, const GitResult &result) {
                                  run->values.insert(name, {firstLine(result.standardOutput)});
                              });
    }
    // Versions by their shared names (what the server calls them), and this computer's copy of each
    // (gitease/<you>/<version>), which is what a command pointing at one here needs.
    run->values.insert(QStringLiteral("branch"), {status.branch});
    operation->addCommand(GitCommand{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads")}, root},
                          [this, run](ScriptedGitOperation &, const GitResult &result) {
                              QStringList versions;
                              QStringList branches;
                              const QStringList refs = Actions::outputItems(result.standardOutput);
                              for (const QString &ref : refs) {
                                  const QString branch = ref.mid(int(QStringLiteral("refs/heads/").size()));
                                  const QString version = versionOfBranch(branch);
                                  if (version.isEmpty() || versions.contains(version))
                                      continue;
                                  const QString own = localBranch(version);
                                  versions.append(version);
                                  branches.append(refs.contains(QStringLiteral("refs/heads/") + own) ? own : branch);
                              }
                              run->values.insert(QStringLiteral("versions"), versions);
                              run->values.insert(QStringLiteral("branches"), branches);
                          });

    // The person's own: asked for, picked, or a fixed list.
    const Actions::Values known = Actions::knownValues(action, answers);
    for (auto it = known.cbegin(); it != known.cend(); ++it)
        run->values.insert(it.key(), it.value());

    // Anything that changes the project gets a safety copy first, like the Git console (docs/05). The risks
    // are the ones the Run window showed with these answers; no command may go beyond its step's.
    run->shown = Actions::risks(action, known);
    const bool onlyLooks = std::all_of(run->shown.cbegin(), run->shown.cend(),
                                       [](const CommandSafety::Assessment &one) { return one.risk == CommandSafety::Risk::ReadOnly; });
    if (!onlyLooks && status.hasFirstSnapshot()) {
        addCreateBackupSteps(*operation, root, QStringLiteral("action"), currentVersionForKeeping());
        const QString headRef = QStringLiteral("refs/gitease/before-action/%1")
                                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
        operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), headRef, QStringLiteral("HEAD")}),
                              [](ScriptedGitOperation &, const GitResult &) {});
    }

    addActionStepSteps(*operation, root, run, 0);
    if (!onlyLooks)
        addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addActionStepSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<ActionRun> run, int index)
{
    operation.addAction([this, root, run, index](ScriptedGitOperation &self) {
        if (index >= run->action.steps.size())
            return;
        const ActionStep &step = run->action.steps.at(index);
        const bool wanted = step.when == ActionStep::When::Always
            || (step.when == ActionStep::When::IfPreviousWorked && run->previousWorked)
            || (step.when == ActionStep::When::IfPreviousFailed && !run->previousWorked);
        if (!wanted) {
            ActionOutput skipped;
            skipped.step = index;
            skipped.skipped = true;
            if (run->onOutput)
                run->onOutput(skipped);
            addActionStepSteps(self, root, run, index + 1);
            return;
        }

        ActionProblem problem;
        const std::optional<QList<QStringList>> commands = Actions::expand(step, run->values, &problem);
        if (!commands) {
            self.failWith(blocked(QStringLiteral("guard_actionStepFailed"),
                                  {{QStringLiteral("step"), index + 1},
                                   {QStringLiteral("problem"), L(QStringLiteral("actions.problem.") + problem.key, problem.params)}}));
            return;
        }
        // A value filled in while it runs (a kept output, a file name, a version) must not make a command
        // riskier than the Run window said: "-D" kept from one step turning "branch {x} old" into a deletion.
        const CommandSafety::Risk allowed = run->shown.value(index).risk;
        for (const QStringList &arguments : *commands) {
            const CommandSafety::Assessment risk = CommandSafety::assess(arguments);
            if (risk.risk > allowed || risk.risk == CommandSafety::Risk::Blocked) {
                self.failWith(blocked(QStringLiteral("guard_actionValueRaisedRisk"),
                                      {{QStringLiteral("step"), index + 1},
                                       {QStringLiteral("command"), CommandSafety::joinCommandLine(arguments)},
                                       {QStringLiteral("why"), risk.explanation}}));
                return;
            }
        }
        if (commands->isEmpty()) {
            ActionOutput skipped;
            skipped.step = index;
            skipped.skipped = true;
            if (run->onOutput)
                run->onOutput(skipped);
        }

        auto kept = std::make_shared<QStringList>();
        auto worked = std::make_shared<bool>(true);
        for (const QStringList &arguments : *commands) {
            const bool looks = CommandSafety::assess(arguments).risk == CommandSafety::Risk::ReadOnly;
            GitCommand command = looks ? GitCommand{arguments, root} : writeCommand(root, arguments);
            command.readOnly = looks;
            self.addCommand(command, [run, index, arguments, command, kept, worked, step](ScriptedGitOperation &next, const GitResult &result) {
                ActionOutput output;
                output.step = index;
                output.arguments = arguments;
                output.output = result.standardOutput;
                if (!result.standardError.isEmpty())
                    output.output += (output.output.isEmpty() ? QByteArray() : QByteArray("\n")) + result.standardError.toUtf8();
                output.failed = !result.succeeded();
                if (run->onOutput)
                    run->onOutput(output);
                *kept += Actions::outputItems(result.standardOutput);
                if (result.succeeded())
                    return;
                *worked = false;
                // A step that only runs when this one fails is the plan for it: carry on to it.
                const bool handled = index + 1 < run->action.steps.size()
                    && run->action.steps.at(index + 1).when == ActionStep::When::IfPreviousFailed;
                if (!step.keepGoing && !handled) {
                    // Which step, which command and git's own words, rather than a general message.
                    const QString said = QString::fromUtf8(output.output).trimmed().section(QLatin1Char('\n'), -1).trimmed();
                    next.failWith(blocked(QStringLiteral("guard_actionCommandFailed"),
                                          {{QStringLiteral("step"), index + 1},
                                           {QStringLiteral("command"), CommandSafety::joinCommandLine(arguments)},
                                           {QStringLiteral("said"), said}}));
                }
            });
        }
        self.addAction([this, root, run, index, kept, worked, step](ScriptedGitOperation &next) {
            run->previousWorked = *worked;
            if (!step.keepAs.isEmpty())
                run->values.insert(step.keepAs, *kept);
            addActionStepSteps(next, root, run, index + 1);
        });
    });
}

} // namespace gitease::core
