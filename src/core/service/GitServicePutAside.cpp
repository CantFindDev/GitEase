// GitService: putting unsaved work aside, bringing it (or a safety backup) back, and looking inside.

#include "core/service/GitService.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/parsing/LogParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

// Put-aside work that GitEase brings back by itself when the user returns.
bool isAutomaticReason(const QString &reason)
{
    return reason == QLatin1StringView("switch") || reason == QLatin1StringView("visit")
           || reason == QLatin1StringView("bring-in") || reason == QLatin1StringView("sync")
           || reason == QLatin1StringView("big-files");
}

QStringList nulSeparatedPaths(const QByteArray &output)
{
    QStringList paths;
    for (const QByteArray &path : output.split('\0')) {
        if (!path.isEmpty())
            paths.append(QString::fromUtf8(path));
    }
    return paths;
}

} // namespace

void GitService::addApplyEntrySteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry)
{
    // `stash apply` merges the kept changes into the folder three-way, so work kept on an older
    // snapshot still lands correctly. Files both sides changed are left for the user to decide.
    const GitCommand apply = writeCommand(root, {QStringLiteral("stash"), QStringLiteral("apply"), entry.id});
    operation.addCommand(apply, [root, entry, apply](ScriptedGitOperation &step, const GitResult &result) {
        if (result.succeeded()) {
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), entry.ref, entry.id}));
            return;
        }
        const GitCommand unmerged{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
        step.addCommand(unmerged, [root, entry, apply, result](ScriptedGitOperation &next, const GitResult &listResult) {
            if (listResult.succeeded() && !listResult.standardOutput.isEmpty()) {
                // Some files clash: remember which entry is being brought back until the user decides.
                addSetConfigSteps(next, root, QStringLiteral("bringbackpending"), entry.ref);
                return;
            }
            const QString output = QString::fromUtf8(result.standardOutput) + result.standardError;
            if (output.contains(QLatin1StringView("already exists")) || output.contains(QLatin1StringView("would be overwritten"))) {
                next.failWith(UserFacingError{UserFacingError::Kind::NotAllowed, text("Some files are in the way"),
                                              text("Files with the same names already exist in the project folder."),
                                              text("Move or rename those files, then try again."),
                                              GitErrorTranslator::formatDetails(apply, result)});
                return;
            }
            next.failWith(apply, result);
        });
    });
}

void GitService::addAutoBringBackSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                       bool allowMovedBase)
{
    if (version.isEmpty())
        return;
    auto head = std::make_shared<QString>();
    auto entries = std::make_shared<QList<PutAsideEntry>>();
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, root},
                         [head](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *head = firstLine(result.standardOutput);
                         });
    operation.addCommand(GitCommand{SafetyPoints::listArguments(), root},
                         [entries](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *entries = SafetyPoints::parseEntries(result.standardOutput);
                         });
    operation.addAction([this, root, version, allowMovedBase, head, entries](ScriptedGitOperation &step) {
        for (const PutAsideEntry &entry : std::as_const(*entries)) { // newest first
            if (entry.kind != PutAsideEntry::Kind::PutAside || entry.versionName != version || !entry.canBringBack()
                || !isAutomaticReason(entry.reason))
                continue;
            const bool sameBase = entry.baseId == *head;
            // These three leave the version pointing at different snapshots than the work was taken from.
            const bool followsNewSnapshots = entry.reason == QLatin1StringView("bring-in")
                                             || entry.reason == QLatin1StringView("sync")
                                             || entry.reason == QLatin1StringView("big-files");
            if (!sameBase && !(allowMovedBase && followsNewSnapshots))
                continue;
            addApplyEntrySteps(step, root, entry);
            return;
        }
    });
}

GitOperation *GitService::putAside(std::function<void(const QString &ref)> onPutAside)
{
    const QString description = tr("Putting changes aside");
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (!m_state->status().hasUnsavedChanges())
        return enqueue(blockedOperation(description, notAllowed(tr("Nothing to put aside"), tr("There are no unsaved changes."))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto ref = std::make_shared<QString>();
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("manual"), currentVersionForKeeping(), ref);
    if (onPutAside)
        operation->addAction([ref, onPutAside](ScriptedGitOperation &) { onPutAside(*ref); });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::bringBack(const PutAsideEntry &entry)
{
    const QString description = tr("Bringing work back");
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (!entry.canBringBack()) {
        return enqueue(blockedOperation(description, notAllowed(tr("This can't be brought back automatically"),
            tr("It was kept before the project had its first snapshot."),
            tr("Look inside it to see the files it holds."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    // Whatever is unsaved right now is kept too, so bringing work back never overwrites anything.
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("bring-back"), currentVersionForKeeping());
    addApplyEntrySteps(*operation, root, entry);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::forgetPutAside(const PutAsideEntry &entry)
{
    auto *operation = newOperation(tr("Removing kept work"));
    operation->addCommand(writeCommand(m_state->root(), {QStringLiteral("update-ref"), QStringLiteral("-d"), entry.ref, entry.id}));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::loadPutAsideFiles(const PutAsideEntry &entry,
                                            std::function<void(const QList<FileChange> &)> onResult)
{
    auto *operation = newOperation(tr("Looking inside kept work"));
    const QString root = m_state->root();
    auto files = std::make_shared<QList<FileChange>>();

    if (entry.canBringBack()) {
        const GitCommand changed{{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("-M"),
                                  QStringLiteral("--name-status"), QStringLiteral("--no-commit-id"), entry.baseId, entry.id},
                                 root};
        operation->addCommand(changed, [changed, files](ScriptedGitOperation &self, const GitResult &result) {
            std::optional<QList<FileChange>> parsed = result.succeeded() ? parseNameStatus(result.standardOutput) : std::nullopt;
            if (!result.succeeded())
                self.failWith(changed, result);
            else if (!parsed)
                self.failWith(GitErrorTranslator::unexpectedOutput(changed, result));
            else
                *files = std::move(*parsed);
        });
    } else {
        const GitCommand all{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("--name-only"), entry.id}, root};
        operation->addCommand(all, [all, files](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded()) {
                self.failWith(all, result);
                return;
            }
            for (const QString &path : nulSeparatedPaths(result.standardOutput))
                files->append({path, {}, ChangeKind::New, 'A', '.'});
        });
    }

    // Git's stash keeps brand-new files in a separate third parent.
    if (entry.kind == PutAsideEntry::Kind::PutAside) {
        const QString newFilesCommit = entry.id + QStringLiteral("^3");
        const GitCommand hasNewFiles{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                      newFilesCommit + QStringLiteral("^{commit}")},
                                     root};
        operation->addCommand(hasNewFiles, [root, newFilesCommit, files](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded())
                return;
            const GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"),
                                   QStringLiteral("--name-only"), newFilesCommit},
                                  root};
            self.addCommand(list, [files](ScriptedGitOperation &, const GitResult &listResult) {
                if (!listResult.succeeded())
                    return;
                for (const QString &path : nulSeparatedPaths(listResult.standardOutput))
                    files->append({path, {}, ChangeKind::New, '?', '?'}); // '?' = lives in the new-files commit
            });
        });
    }

    operation->addAction([files, onResult](ScriptedGitOperation &) { onResult(*files); });
    return enqueue(operation);
}

GitOperation *GitService::loadPutAsideDiff(const PutAsideEntry &entry, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult)
{
    replacePendingDiff(nullptr);
    auto *operation = newOperation(tr("Preparing the preview"));
    const bool inNewFilesCommit = entry.kind == PutAsideEntry::Kind::PutAside && file.indexCode == '?';
    const DiffLoader::Revisions revisions{entry.baseId, inNewFilesCommit ? entry.id + QStringLiteral("^3") : entry.id};
    DiffLoader::addSteps(*operation, m_state->root(), file, revisions, std::move(onResult));
    m_pendingDiff = operation;
    return enqueue(operation);
}

} // namespace gitease::core
