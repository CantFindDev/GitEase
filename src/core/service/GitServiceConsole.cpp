#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: the Help tab's Git console.

#include "core/errors/UserFacingError.h"

#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

} // namespace

GitOperation *GitService::runConsoleCommand(const QStringList &arguments, bool lookOnly,
                                            std::function<void(const GitResult &)> onResult,
                                            std::function<void(const QString &)> onBackup)
{
    const QString description = L(QStringLiteral("operation.runningGit"), {{QStringLiteral("command"), arguments.value(0)}});
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectForConsole"))));
    }
    auto *operation = newOperation(description);
    const QString root = m_state->root();

    if (!lookOnly && m_state->status().hasFirstSnapshot()) {
        // Everything needed to get back: the files (as a backup entry) and where the version pointed.
        auto backupRef = std::make_shared<QString>();
        addCreateBackupSteps(*operation, root, QStringLiteral("console"), currentVersionForKeeping(), backupRef);
        const QString headRef = QStringLiteral("refs/gitease/before-console/%1")
                                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
        operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), headRef, QStringLiteral("HEAD")}),
                              [](ScriptedGitOperation &, const GitResult &) {});
        if (onBackup)
            operation->addAction([backupRef, onBackup](ScriptedGitOperation &) { onBackup(*backupRef); });
    }

    GitCommand command{QStringList{QStringLiteral("-c"), QStringLiteral("color.ui=always")} + arguments, root};
    command.readOnly = lookOnly;
    operation->addCommand(command, [onResult](ScriptedGitOperation &, const GitResult &result) {
        onResult(result); // the console shows git's own answer, success or not
    });
    if (!lookOnly)
        addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
