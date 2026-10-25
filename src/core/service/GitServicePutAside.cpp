#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: putting unsaved work aside, bringing it (or a safety backup) back, and looking inside.

#include "core/errors/UserFacingError.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/log/Log.h"
#include "core/model/BringBack.h"
#include "core/parsing/LogParser.h"
#include "core/safety/BackupRetention.h"
#include "core/safety/OpenRepairs.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

/// Measures every safety copy into `sizes`, newest first. Never fails the operation: what can't be
/// read counts as nothing.
void addMeasureBackupsSteps(ScriptedGitOperation &operation, const QString &root,
                            std::shared_ptr<QList<BackupSize>> sizes)
{
    operation.addCommand(GitCommand{SafetyPoints::listArguments(), root}, [root, sizes](ScriptedGitOperation &step, const GitResult &listed) {
        if (!listed.succeeded())
            return;
        auto backups = std::make_shared<QList<PutAsideEntry>>(
            BackupRetention::backupsNewestFirst(SafetyPoints::parseEntries(listed.standardOutput)));
        *sizes = BackupRetention::attributeSizes(*backups, {}, {});
        if (backups->isEmpty())
            return;
        GitCommand held{{QStringLiteral("diff-tree"), QStringLiteral("--stdin"), QStringLiteral("-r"), QStringLiteral("-z"),
                         QStringLiteral("--root"), QStringLiteral("--no-renames")}, root};
        held.standardInput = BackupRetention::diffTreeInput(*backups);
        step.addCommand(held, [root, backups, sizes](ScriptedGitOperation &next, const GitResult &diffed) {
            if (!diffed.succeeded())
                return;
            auto objects = std::make_shared<QHash<QString, QStringList>>(BackupRetention::parseHeldObjects(diffed.standardOutput));
            QSet<QString> unique;
            QByteArray input;
            for (const QStringList &ids : std::as_const(*objects)) {
                for (const QString &id : ids) {
                    if (!unique.contains(id)) {
                        unique.insert(id);
                        input += id.toLatin1() + '\n';
                    }
                }
            }
            if (input.isEmpty())
                return;
            GitCommand sized{{QStringLiteral("cat-file"), QStringLiteral("--batch-check=%(objectname) %(objectsize:disk)")}, root};
            sized.standardInput = input;
            next.addCommand(sized, [backups, objects, sizes](ScriptedGitOperation &, const GitResult &checked) {
                if (checked.succeeded())
                    *sizes = BackupRetention::attributeSizes(*backups, *objects, BackupRetention::parseObjectSizes(checked.standardOutput));
            });
        });
    });
}

/// One `update-ref --stdin` that deletes `entries`, each only while it still holds what was read.
GitCommand forgetEntriesCommand(const QString &root, const QList<PutAsideEntry> &entries)
{
    GitCommand command = writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("--stdin")});
    for (const PutAsideEntry &entry : entries)
        command.standardInput += "delete " + entry.ref.toUtf8() + ' ' + entry.id.toLatin1() + '\n';
    return command;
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

// Stops the operation when the entry is no longer kept (it was brought back or forgotten from
// another screen, or by a second click before the list caught up), instead of applying it twice.
void addStillKeptCheck(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry)
{
    const GitCommand check{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), entry.ref}, root};
    operation.addCommand(check, [entry](ScriptedGitOperation &step, const GitResult &result) {
        if (!result.succeeded() || firstLine(result.standardOutput) != entry.id)
            step.failWith(blocked(QStringLiteral("guard_keptWorkGone")));
    });
}

// The entry's files as its list shows them: the changes against its snapshot, then its new files.
void addEntryFilesSteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry,
                        std::shared_ptr<QList<FileChange>> files)
{
    if (entry.canBringBack()) {
        const GitCommand changed{{QStringLiteral("diff-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("-M"),
                                  QStringLiteral("--name-status"), QStringLiteral("--no-commit-id"), entry.baseId, entry.id},
                                 root};
        operation.addCommand(changed, [changed, files](ScriptedGitOperation &self, const GitResult &result) {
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
        operation.addCommand(all, [all, files](ScriptedGitOperation &self, const GitResult &result) {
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
        operation.addCommand(hasNewFiles, [root, newFilesCommit, files](ScriptedGitOperation &self, const GitResult &result) {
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
}

// Every path that differs from the current snapshot in the folder, new files included.
void addUnsavedPathsSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QSet<QString>> paths)
{
    const GitCommand changed{{QStringLiteral("diff"), QStringLiteral("--name-only"), QStringLiteral("-z"),
                              QStringLiteral("--no-renames"), QStringLiteral("HEAD")},
                             root};
    const GitCommand added{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--others"),
                            QStringLiteral("--exclude-standard")},
                           root};
    for (const GitCommand &command : {changed, added}) {
        operation.addCommand(command, [paths, command](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded()) {
                self.failWith(command, result);
                return;
            }
            for (const QString &path : nulSeparatedPaths(result.standardOutput))
                paths->insert(path);
        });
    }
}

// The paths a plan names, with the old name of each renamed file beside its new one.
QSet<QString> withOriginalNames(const QStringList &paths, const QList<FileChange> &files)
{
    QSet<QString> result(paths.cbegin(), paths.cend());
    for (const FileChange &file : files) {
        if (!file.originalPath.isEmpty() && result.contains(file.path))
            result.insert(file.originalPath);
    }
    return result;
}

// Puts `paths` back to how the current snapshot has them; a path it doesn't have is removed.
void addRevertToSnapshotSteps(ScriptedGitOperation &operation, const QString &root, const QSet<QString> &paths)
{
    for (const QString &path : paths) {
        const GitCommand known{{QStringLiteral("cat-file"), QStringLiteral("-e"), QStringLiteral("HEAD:") + path}, root};
        operation.addCommand(known, [root, path](ScriptedGitOperation &step, const GitResult &result) {
            if (result.succeeded()) {
                step.addCommand(literalPathCommand(root, {QStringLiteral("checkout"), QStringLiteral("HEAD")}, path));
                return;
            }
            QFile::remove(PathUtils::absolutePath(root, path));
            step.addCommand(literalPathCommand(root, {QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("--cached"),
                                                      QStringLiteral("--ignore-unmatch")},
                                               path));
        });
    }
}

// Writes the kept version of each of `paths` beside the folder's own, under a free "(put aside copy)" name.
void addKeptCopySteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry,
                      const QStringList &paths, const QList<FileChange> &files, std::shared_ptr<QStringList> written)
{
    for (const QString &path : paths) {
        const auto file = std::find_if(files.cbegin(), files.cend(), [&](const FileChange &f) { return f.path == path; });
        const bool inNewFiles = file != files.cend() && file->indexCode == '?';
        const QString source = (inNewFiles ? entry.id + QStringLiteral("^3") : entry.id) + QLatin1Char(':') + path;
        const GitCommand blob{{QStringLiteral("cat-file"), QStringLiteral("blob"), source}, root};
        operation.addCommand(blob, [root, path, blob, written](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded()) {
                step.failWith(blob, result);
                return;
            }
            const QString copy = sideCopyPath(path, L(QStringLiteral("bringBack.copyLabel")), [&root](const QString &candidate) {
                return QFileInfo::exists(PathUtils::absolutePath(root, candidate));
            });
            QFile out(PathUtils::absolutePath(root, copy));
            if (!out.open(QIODevice::WriteOnly) || out.write(result.standardOutput) != result.standardOutput.size())
                step.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
            else
                written->append(copy);
        });
    }
}

// The entry now holds only `rest`, or is gone when nothing is left. Refused if it changed meanwhile.
void addSettleEntrySteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry, const QString &rest)
{
    operation.addCommand(rest.isEmpty() ? writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), entry.ref, entry.id})
                                        : writeCommand(root, {QStringLiteral("update-ref"), entry.ref, rest, entry.id}));
}

// Reads what each of `paths` holds in the folder now, as git's object ids; a missing file reads as empty.
void addContentSteps(ScriptedGitOperation &operation, const QString &root, const QStringList &paths,
                     std::shared_ptr<QHash<QString, QByteArray>> contents)
{
    operation.addAction([root, paths, contents](ScriptedGitOperation &step) {
        QStringList present;
        for (const QString &path : paths) {
            if (QFileInfo::exists(PathUtils::absolutePath(root, path)))
                present.append(path);
            else
                contents->insert(path, {});
        }
        if (present.isEmpty())
            return;
        GitCommand hash{{QStringLiteral("hash-object"), QStringLiteral("--no-filters"), QStringLiteral("--stdin-paths")}, root};
        hash.standardInput = present.join(QLatin1Char('\n')).toUtf8() + '\n';
        step.addCommand(hash, [present, contents, hash](ScriptedGitOperation &next, const GitResult &result) {
            const QList<QByteArray> ids = result.standardOutput.trimmed().split('\n');
            if (!result.succeeded() || ids.size() != present.size()) {
                next.failWith(hash, result);
                return;
            }
            for (qsizetype i = 0; i < present.size(); ++i)
                contents->insert(present[i], ids[i].trimmed());
        });
    });
}

} // namespace

void GitService::addApplyEntrySteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry)
{
    addApplyKeptSteps(operation, root, entry, entry.id, {});
}

void GitService::addApplyKeptSteps(ScriptedGitOperation &operation, const QString &root, const PutAsideEntry &entry,
                                   const QString &taken, const QString &rest, std::shared_ptr<bool> waiting)
{
    // `stash apply` merges the kept changes into the folder three-way, so work kept on an older
    // snapshot still lands correctly. Files both sides changed are left for the user to decide.
    const GitCommand apply = writeCommand(root, {QStringLiteral("stash"), QStringLiteral("apply"), taken});
    operation.addCommand(apply, [root, entry, rest, apply, waiting](ScriptedGitOperation &step, const GitResult &result) {
        if (result.succeeded()) {
            addSettleEntrySteps(step, root, entry, rest);
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), QString::fromLatin1(kBringBackBefore)}),
                            [](ScriptedGitOperation &, const GitResult &) {});
            return;
        }
        const GitCommand unmerged{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
        step.addCommand(unmerged, [root, entry, rest, apply, result, waiting](ScriptedGitOperation &next, const GitResult &listResult) {
            if (listResult.succeeded() && !listResult.standardOutput.isEmpty()) {
                if (waiting)
                    *waiting = true;
                // Some files clash: remember what is being brought back until the user decides.
                addSetConfigSteps(next, root, QStringLiteral("bringbackpending"), entry.ref);
                addSetConfigSteps(next, root, QStringLiteral("bringbackfrom"), entry.id);
                if (!rest.isEmpty())
                    next.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QString::fromLatin1(kBringBackRest), rest}));
                return;
            }
            const QString output = QString::fromUtf8(result.standardOutput) + result.standardError;
            if (output.contains(QLatin1StringView("already exists")) || output.contains(QLatin1StringView("would be overwritten"))) {
                next.failWith(problem(UserFacingError::Kind::NotAllowed, QStringLiteral("guard_filesInTheWay"), {}, GitErrorTranslator::formatDetails(apply, result)));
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
                || !isAutomaticPutAsideReason(entry.reason))
                continue;
            const bool sameBase = entry.baseId == *head;
            // These leave the version pointing at different snapshots than the work was taken from.
            const bool followsNewSnapshots = entry.reason == QLatin1StringView("bring-in") || entry.reason == QLatin1StringView("line-up")
                                             || entry.reason == QLatin1StringView("sync")
                                             || entry.reason == QLatin1StringView("big-files")
                                             || entry.reason == QLatin1StringView("reverse");
            if (!sameBase && !(allowMovedBase && followsNewSnapshots))
                continue;
            addApplyEntrySteps(step, root, entry);
            return;
        }
    });
}

GitOperation *GitService::putAside(std::function<void(const QString &ref)> onPutAside)
{
    const QString description = L(QStringLiteral("operation.puttingAside"));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (!m_state->status().hasUnsavedChanges())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_nothingToPutAside"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto ref = std::make_shared<QString>();
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("manual"), currentVersionForKeeping(), ref);
    if (onPutAside)
        operation->addAction([ref, onPutAside](ScriptedGitOperation &) { onPutAside(*ref); });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::putAsideFiles(const QStringList &paths)
{
    const QString description = L(QStringLiteral("operation.puttingAside"));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (paths.isEmpty() || !m_state->status().hasUnsavedChanges())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_nothingToPutAside"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("manual"), currentVersionForKeeping(), {}, paths);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::bringBack(const PutAsideEntry &entry, const BringBackRequest &request,
                                    std::function<void(const BringBackResult &)> onResult)
{
    const QString description = L(QStringLiteral("operation.bringingBack"));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (!entry.canBringBack()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_keptBeforeFirstSnapshot"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString version = currentVersionForKeeping();
    addStillKeptCheck(*operation, root, entry);
    auto files = std::make_shared<QList<FileChange>>();
    auto unsaved = std::make_shared<QSet<QString>>();
    auto head = std::make_shared<QString>();
    addEntryFilesSteps(*operation, root, entry, files);
    addUnsavedPathsSteps(*operation, root, unsaved);
    operation->addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, root},
                          [head](ScriptedGitOperation &, const GitResult &result) { *head = firstLine(result.standardOutput); });

    // Unsaved work stays where it is: only files the person chose to replace are touched, and those
    // go to a safety copy first. Nothing new is ever put aside.
    operation->addAction([this, root, version, entry, request, files, unsaved, head, onResult](ScriptedGitOperation &step) {
        const BringBackPlan plan = planBringBack(*files, *unsaved, request);
        if (!plan.undecided.isEmpty()) {
            step.failWith(blocked(QStringLiteral("guard_bringBackClash"), {{QStringLiteral("files"), plan.undecided.join(QStringLiteral(", "))}}));
            return;
        }
        if (plan.bringsNothing()) {
            step.failWith(blocked(QStringLiteral("guard_nothingToBringBack")));
            return;
        }
        auto result = std::make_shared<BringBackResult>();
        result->entry = entry;
        result->broughtBack = plan.apply;
        result->replaced = plan.overwrite;
        result->left = int(plan.stay.size());
        auto safetyCopy = std::make_shared<QString>();
        if (!plan.overwrite.isEmpty()) {
            addCreateBackupSteps(step, root, QStringLiteral("bring-back"), version, safetyCopy);
            addRevertToSnapshotSteps(step, root, withOriginalNames(plan.overwrite, *files));
        }
        auto split = std::make_shared<SafetyPoints::Split>();
        if (plan.stay.isEmpty() && plan.asCopy.isEmpty()) {
            split->taken = entry.id;
        } else {
            const QSet<QString> take = withOriginalNames(plan.apply, *files);
            SafetyPoints::addSplitSteps(step, root, entry, take, take | withOriginalNames(plan.asCopy, *files), split);
        }
        auto copies = std::make_shared<QStringList>();
        addKeptCopySteps(step, root, entry, plan.asCopy, *files, copies);
        const bool mayNeedDecisions = entry.baseId != *head;
        const QStringList touchedInPlace = QStringList(withOriginalNames(plan.apply, *files).values());
        auto waiting = std::make_shared<bool>(false);
        auto contents = std::make_shared<QHash<QString, QByteArray>>();
        step.addAction([this, root, entry, split, mayNeedDecisions, waiting](ScriptedGitOperation &next) {
            if (split->taken.isEmpty()) {
                addSettleEntrySteps(next, root, entry, split->rest);
                return;
            }
            if (mayNeedDecisions)
                SafetyPoints::addKeepStateSteps(next, root, QString::fromLatin1(kBringBackBefore));
            addApplyKeptSteps(next, root, entry, split->taken, split->rest, waiting);
        });
        step.addAction([root, touchedInPlace, copies, contents, waiting](ScriptedGitOperation &next) {
            if (!*waiting)
                addContentSteps(next, root, touchedInPlace + *copies, contents);
        });
        step.addAction([result, split, safetyCopy, copies, contents, waiting, onResult](ScriptedGitOperation &) {
            result->restId = split->rest;
            result->copies = *copies;
            result->safetyCopyRef = *safetyCopy;
            result->contents = *contents;
            result->waitingForDecisions = *waiting;
            if (onResult)
                onResult(*result);
        });
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::undoBringBack(const BringBackResult &result)
{
    const QString description = L(QStringLiteral("operation.undoingBringBack"));
    if (result.waitingForDecisions || result.contents.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_bringBackUndoMoved"))));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const PutAsideEntry &entry = result.entry;
    const GitCommand now{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), entry.ref}, root};
    operation->addCommand(now, [result](ScriptedGitOperation &step, const GitResult &found) {
        const QString current = found.succeeded() ? firstLine(found.standardOutput) : QString();
        if (current != result.restId)
            step.failWith(blocked(QStringLiteral("guard_bringBackUndoMoved")));
    });

    const QStringList paths = result.contents.keys();
    auto contents = std::make_shared<QHash<QString, QByteArray>>();
    addContentSteps(*operation, root, paths, contents);
    operation->addAction([root, result, contents](ScriptedGitOperation &step) {
        QStringList edited;
        for (auto it = result.contents.cbegin(); it != result.contents.cend(); ++it) {
            if (contents->value(it.key()) != it.value())
                edited.append(it.key());
        }
        if (!edited.isEmpty()) {
            edited.sort();
            step.failWith(blocked(QStringLiteral("guard_bringBackUndoEdited"), {{QStringLiteral("files"), edited.join(QStringLiteral(", "))}}));
            return;
        }

        for (const QString &copy : result.copies)
            QFile::remove(PathUtils::absolutePath(root, copy));
        const QSet<QString> replaced(result.replaced.cbegin(), result.replaced.cend());
        QSet<QString> backToSnapshot;
        for (auto it = result.contents.cbegin(); it != result.contents.cend(); ++it) {
            if (!replaced.contains(it.key()) && !result.copies.contains(it.key()))
                backToSnapshot.insert(it.key());
        }
        addRevertToSnapshotSteps(step, root, backToSnapshot);
        for (const QString &path : result.replaced) {
            const GitCommand theirs{{QStringLiteral("cat-file"), QStringLiteral("blob"), result.safetyCopyRef + QLatin1Char(':') + path}, root};
            step.addCommand(theirs, [root, path](ScriptedGitOperation &next, const GitResult &blob) {
                const QString absolute = PathUtils::absolutePath(root, path);
                if (!blob.succeeded()) {
                    QFile::remove(absolute);
                    return;
                }
                QFile out(absolute);
                if (!out.open(QIODevice::WriteOnly) || out.write(blob.standardOutput) != blob.standardOutput.size())
                    next.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
            });
        }
        const PutAsideEntry &kept = result.entry;
        step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), kept.ref, kept.id, result.restId}));
        if (!result.safetyCopyRef.isEmpty())
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), result.safetyCopyRef}));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::checkBringBack(const PutAsideEntry &entry,
                                         std::function<void(const QList<FileChange> &files, const QStringList &clashes)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.lookingInsideKeptWork")));
    const QString root = m_state->root();
    addStillKeptCheck(*operation, root, entry);
    auto files = std::make_shared<QList<FileChange>>();
    auto unsaved = std::make_shared<QSet<QString>>();
    addEntryFilesSteps(*operation, root, entry, files);
    addUnsavedPathsSteps(*operation, root, unsaved);
    operation->addAction([files, unsaved, onResult](ScriptedGitOperation &) { onResult(*files, clashingFiles(*files, *unsaved)); });
    return enqueue(operation);
}

GitOperation *GitService::forgetPutAside(const PutAsideEntry &entry)
{
    auto *operation = newOperation(L(QStringLiteral("operation.forgettingKeptWork")));
    addStillKeptCheck(*operation, m_state->root(), entry);
    operation->addCommand(writeCommand(m_state->root(), {QStringLiteral("update-ref"), QStringLiteral("-d"), entry.ref, entry.id}));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::forgetAllBackups()
{
    const QString description = L(QStringLiteral("operation.forgettingSafetyCopies"));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const GitCommand list{SafetyPoints::listArguments(), root};
    operation->addCommand(list, [root, list](ScriptedGitOperation &step, const GitResult &listed) {
        if (!listed.succeeded()) {
            step.failWith(list, listed);
            return;
        }
        const QList<PutAsideEntry> backups = BackupRetention::backupsNewestFirst(SafetyPoints::parseEntries(listed.standardOutput));
        if (!backups.isEmpty())
            step.addCommand(forgetEntriesCommand(root, backups));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::loadBackupUsage(std::function<void(const BackupUsage &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.measuringSafetyCopies")));
    auto sizes = std::make_shared<QList<BackupSize>>();
    addMeasureBackupsSteps(*operation, m_state->root(), sizes);
    operation->addAction([sizes, onResult](ScriptedGitOperation &) { onResult(BackupRetention::usage(*sizes)); });
    return enqueue(operation);
}

void GitService::setBackupLimits(const BackupLimits &limits)
{
    if (limits == m_backupLimits)
        return;
    m_backupLimits = limits;
    tidyBackups();
}

void GitService::addCreateBackupSteps(ScriptedGitOperation &operation, const QString &root, const QString &reason,
                                      const QString &versionName, std::shared_ptr<QString> createdRef)
{
    SafetyPoints::addCreateSteps(operation, root, reason, versionName, std::move(createdRef));
    operation.addAction([this](ScriptedGitOperation &) { tidyBackups(); });
}

void GitService::tidyBackups()
{
    if (m_tidyQueued || !m_state->isOpen())
        return;
    m_tidyQueued = true;
    auto *operation = newOperation(L(QStringLiteral("operation.tidyingSafetyCopies")));
    connect(operation, &QObject::destroyed, this, [this] { m_tidyQueued = false; });
    const QString root = m_state->root();
    auto sizes = std::make_shared<QList<BackupSize>>();
    operation->addAction([this](ScriptedGitOperation &) { m_tidyQueued = false; });
    addMeasureBackupsSteps(*operation, root, sizes);
    operation->addAction([this, root, sizes](ScriptedGitOperation &step) {
        const QList<PutAsideEntry> forget = BackupRetention::toForget(*sizes, m_backupLimits);
        if (forget.isEmpty() || m_state->root() != root)
            return;
        qCInfo(logBackup).noquote() << "forgetting" << forget.size() << "old safety copies";
        step.addCommand(forgetEntriesCommand(root, forget), [](ScriptedGitOperation &, const GitResult &) {});
        addStatusSteps(step);
    });
    enqueue(operation);
}

GitOperation *GitService::loadPutAsideFiles(const PutAsideEntry &entry,
                                            std::function<void(const QList<FileChange> &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.lookingInsideKeptWork")));
    auto files = std::make_shared<QList<FileChange>>();
    addEntryFilesSteps(*operation, m_state->root(), entry, files);
    operation->addAction([files, onResult](ScriptedGitOperation &) { onResult(*files); });
    return enqueue(operation);
}

GitOperation *GitService::loadPutAsideDiff(const PutAsideEntry &entry, const FileChange &file,
                                           std::function<void(const FileDiff &)> onResult,
                                           const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const bool inNewFilesCommit = entry.kind == PutAsideEntry::Kind::PutAside && file.indexCode == '?';
    const DiffLoader::Revisions revisions{entry.baseId, inNewFilesCommit ? entry.id + QStringLiteral("^3") : entry.id};
    DiffLoader::addSteps(*operation, m_state->root(), file, revisions, std::move(onResult));
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

} // namespace gitease::core
