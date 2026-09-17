// GitService: versions, visiting old snapshots, bringing one version into another, and deciding
// about files both sides changed.

#include "core/service/GitService.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/model/VersionNames.h"
#include "core/parsing/DiffParser.h"
#include "core/parsing/LogParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

QString branchRef(const QString &version)
{
    return QStringLiteral("refs/heads/") + version;
}

// Checks that `name` is usable and not taken; fails the operation otherwise.
void addNewNameChecks(ScriptedGitOperation &operation, const QString &root, const QString &name)
{
    const GitCommand format{{QStringLiteral("check-ref-format"), QStringLiteral("--branch"), name}, root};
    operation.addCommand(format, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(notAllowed(text("That name can't be used"),
                                     text("\"%1\" isn't a name Git accepts for a version.").arg(name),
                                     text("Try a simpler name, for example \"cover-ideas\".")));
        }
    });
    const GitCommand exists{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), branchRef(name)}, root};
    operation.addCommand(exists, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded()) {
            self.failWith(notAllowed(text("That name is taken"), text("A version called \"%1\" already exists.").arg(name),
                                     text("Choose a different name.")));
        }
    });
}

// "<mode> <object> <stage>\t<path>\0" -> stages present for the path.
QSet<int> parseStages(const QByteArray &output)
{
    QSet<int> stages;
    for (const QByteArray &record : output.split('\0')) {
        const qsizetype tab = record.indexOf('\t');
        if (tab < 0)
            continue;
        const QList<QByteArray> fields = record.left(tab).split(' ');
        if (fields.size() == 3)
            stages.insert(fields[2].toInt());
    }
    return stages;
}

bool hasConflictMarkers(const QByteArray &content)
{
    static const QRegularExpression markers(QStringLiteral("(^|\\n)(<<<<<<<|>>>>>>>) "));
    return QString::fromUtf8(content.left(8 * 1024 * 1024)).contains(markers);
}

} // namespace

// ---- Versions ----

GitOperation *GitService::loadVersions(std::function<void(const QList<VersionInfo> &)> onResult)
{
    auto *operation = newOperation(tr("Loading versions"));
    const QString root = m_state->root();
    const QString current = currentVersionForKeeping();
    auto versions = std::make_shared<QList<VersionInfo>>();

    const GitCommand list{{QStringLiteral("for-each-ref"),
                           QStringLiteral("--format=%(refname:short)%00%(objectname)%00%(upstream:short)"),
                           QStringLiteral("refs/heads")},
                          root};
    operation->addCommand(list, [list, versions, current](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(list, result);
            return;
        }
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> fields = line.split('\0');
            if (fields.size() < 3 || fields[0].isEmpty())
                continue;
            VersionInfo info;
            info.name = QString::fromUtf8(fields[0]);
            info.tipId = QString::fromLatin1(fields[1]);
            info.upstream = QString::fromUtf8(fields[2]).trimmed();
            info.isCurrent = info.name == current;
            versions->append(info);
        }
    });

    if (m_state->status().hasFirstSnapshot()) {
        const GitCommand merged{{QStringLiteral("branch"), QStringLiteral("--merged"), QStringLiteral("HEAD"),
                                 QStringLiteral("--format=%(refname:short)")},
                                root};
        operation->addCommand(merged, [versions](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            const QStringList names = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            for (VersionInfo &info : *versions)
                info.isMergedIntoCurrent = names.contains(info.name);
        });
        operation->addAction([root, versions](ScriptedGitOperation &self) {
            for (qsizetype i = 0; i < versions->size(); ++i) {
                if (versions->at(i).isCurrent)
                    continue;
                const GitCommand count{{QStringLiteral("rev-list"), QStringLiteral("--count"),
                                        QStringLiteral("HEAD..") + branchRef(versions->at(i).name)}, root};
                self.addCommand(count, [versions, i](ScriptedGitOperation &, const GitResult &result) {
                    if (result.succeeded())
                        (*versions)[i].notInCurrent = QString::fromLatin1(result.standardOutput).trimmed().toInt();
                });
            }
        });
    }

    operation->addAction([versions, onResult](ScriptedGitOperation &) {
        std::stable_sort(versions->begin(), versions->end(), [](const VersionInfo &a, const VersionInfo &b) {
            if (a.isCurrent != b.isCurrent)
                return a.isCurrent;
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
        onResult(*versions);
    });
    return enqueue(operation);
}

GitOperation *GitService::createVersion(const QString &name, const QString &fromSnapshotId)
{
    const QString description = tr("Starting a new version");
    const QString clean = VersionNames::fromUserText(name);
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (clean.isEmpty())
        return enqueue(blockedOperation(description, notAllowed(tr("Choose a name"), tr("The new version needs a name."))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const RepoStatus &status = m_state->status();
    addNewNameChecks(*operation, root, clean);

    QStringList args{QStringLiteral("switch"), QStringLiteral("-c"), clean};
    const bool fromHere = fromSnapshotId.isEmpty() || fromSnapshotId == status.headCommit;
    if (!fromHere) {
        // Unsaved work belongs to the current snapshot, not the old one: keep it aside.
        SafetyPoints::addPutAsideSteps(*operation, root, status.detached ? QStringLiteral("visit") : QStringLiteral("switch"),
                                       currentVersionForKeeping());
        args << fromSnapshotId;
    }
    operation->addCommand(writeCommand(root, args));
    addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::switchVersion(const QString &name)
{
    const QString description = tr("Switching version");
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (name == status.versionName && !status.detached) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }

    const GitCommand exists{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), branchRef(name)}, root};
    operation->addCommand(exists, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(notAllowed(text("That version doesn't exist anymore"), text("There is no version called \"%1\".").arg(name)));
    });

    const QString leaving = currentVersionForKeeping();
    SafetyPoints::addPutAsideSteps(*operation, root, status.detached ? QStringLiteral("visit") : QStringLiteral("switch"), leaving);

    const GitCommand switchCommand = writeCommand(root, {QStringLiteral("switch"), name});
    operation->addCommand(switchCommand, [this, root, leaving, switchCommand](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        // Nothing moved: give the unsaved work straight back, then explain.
        const UserFacingError error = GitErrorTranslator::translate(switchCommand, result);
        addAutoBringBackSteps(self, root, leaving, false);
        self.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
    });
    addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    addAutoBringBackSteps(*operation, root, name, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::renameVersion(const QString &name, const QString &newName)
{
    const QString description = tr("Renaming a version");
    const QString clean = VersionNames::fromUserText(newName);
    if (clean.isEmpty())
        return enqueue(blockedOperation(description, notAllowed(tr("Choose a name"), tr("The version needs a name."))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (clean == name) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }
    addNewNameChecks(*operation, root, clean);
    operation->addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-m"), name, clean}));
    if (m_state->status().visitReturnVersion == name)
        addSetConfigSteps(*operation, root, QStringLiteral("visitreturn"), clean);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::deleteVersion(const QString &name)
{
    const QString description = tr("Deleting a version");
    const RepoStatus &status = m_state->status();
    if ((name == status.versionName && !status.detached) || name == status.visitReturnVersion) {
        return enqueue(blockedOperation(description, notAllowed(tr("You're using this version"),
            tr("\"%1\" is the version you're working in.").arg(name), tr("Switch to another version first."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const GitCommand remove = writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-d"), name});
    operation->addCommand(remove, [remove, name](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        if (result.standardError.contains(QLatin1StringView("not fully merged"))) {
            self.failWith(notAllowed(text("This version has its own snapshots"),
                                     text("\"%1\" has snapshots that aren't in any other version, so deleting it would lose them.").arg(name),
                                     text("Bring it into another version first.")));
            return;
        }
        self.failWith(remove, result);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Visiting old snapshots ----

GitOperation *GitService::visitSnapshot(const Snapshot &snapshot)
{
    const QString description = tr("Opening an old snapshot");
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (snapshot.id.isEmpty() || (status.detached && status.headCommit == snapshot.id)) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }

    const QString leaving = currentVersionForKeeping();
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("visit"), leaving);
    if (!status.isVisiting() && !leaving.isEmpty())
        addSetConfigSteps(*operation, root, QStringLiteral("visitreturn"), leaving);

    const GitCommand detach = writeCommand(root, {QStringLiteral("switch"), QStringLiteral("--detach"), snapshot.id});
    operation->addCommand(detach, [this, root, leaving, detach](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        const UserFacingError error = GitErrorTranslator::translate(detach, result);
        addUnsetConfigSteps(self, root, QStringLiteral("visitreturn"));
        addAutoBringBackSteps(self, root, leaving, false);
        self.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::returnToLatest()
{
    const QString description = tr("Returning to the latest snapshot");
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));

    const QString target = status.visitReturnVersion;
    if (status.isVisiting() && target.isEmpty()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Choose a version to go back to"),
            tr("GitEase doesn't know which version this visit started from."),
            tr("Pick a version from the Versions menu."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (!status.isVisiting()) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }

    // Anything edited while visiting is kept on the old snapshot, never brought back automatically.
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("visit-edits"), QString());
    operation->addCommand(writeCommand(root, {QStringLiteral("switch"), target}));
    addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    addAutoBringBackSteps(*operation, root, target, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Bringing another version in ----

GitOperation *GitService::previewBringIn(const QString &version, std::function<void(const BringInPreview &)> onResult)
{
    auto *operation = newOperation(tr("Looking at what would come in"));
    const QString root = m_state->root();
    auto preview = std::make_shared<BringInPreview>();
    preview->version = version;
    const QString ref = branchRef(version);

    QStringList logArgs{QStringLiteral("log"), QStringLiteral("--max-count=500")};
    logArgs += logFormatArguments();
    logArgs << QStringLiteral("HEAD..") + ref;
    const GitCommand log{logArgs, root};
    operation->addCommand(log, [log, preview](ScriptedGitOperation &self, const GitResult &result) {
        std::optional<QList<Snapshot>> snapshots = result.succeeded() ? parseLog(result.standardOutput) : std::nullopt;
        if (!snapshots)
            self.failWith(log, result);
        else
            preview->snapshots = std::move(*snapshots);
    });

    const GitCommand files{{QStringLiteral("diff"), QStringLiteral("--name-status"), QStringLiteral("-z"), QStringLiteral("-M"),
                            QStringLiteral("HEAD...") + ref},
                           root};
    operation->addCommand(files, [preview](ScriptedGitOperation &, const GitResult &result) {
        if (const auto parsed = result.succeeded() ? parseNameStatus(result.standardOutput) : std::nullopt)
            preview->files = *parsed;
    });

    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), QStringLiteral("HEAD"), ref}, root},
                          [preview](ScriptedGitOperation &, const GitResult &result) { preview->fastForward = result.succeeded(); });
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), ref, QStringLiteral("HEAD")}, root},
                          [preview](ScriptedGitOperation &, const GitResult &result) { preview->alreadyIncluded = result.succeeded(); });

    operation->addAction([preview, onResult](ScriptedGitOperation &) { onResult(*preview); });
    return enqueue(operation);
}

GitOperation *GitService::bringInVersion(const QString &version)
{
    const QString description = tr("Bringing in \"%1\"").arg(version);
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Return to the latest snapshot first"),
            tr("You're looking at an old snapshot."), tr("Choose \"Return to latest\" or \"Keep working from here\" first."))));
    }
    if (version == status.versionName)
        return enqueue(blockedOperation(description, notAllowed(tr("That's this version"), tr("Choose a different version to bring in."))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString current = status.versionName;
    const QString ref = branchRef(version);

    // Moving straight ahead needs no new snapshot (and no name); otherwise one "brought in" snapshot is made.
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), QStringLiteral("HEAD"), ref}, root},
                          [root](ScriptedGitOperation &self, const GitResult &result) {
                              if (!result.succeeded())
                                  addIdentityCheckSteps(self, root);
                          });

    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("bring-in"), current);
    addSetConfigSteps(*operation, root, QStringLiteral("bringinversion"), version);

    GitCommand merge = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--ff"), QStringLiteral("--no-edit"),
                                           QStringLiteral("-m"), tr("Brought in %1").arg(version), ref});
    merge.extraEnvironment.insert(QStringLiteral("GIT_MERGE_AUTOEDIT"), QStringLiteral("no"));
    operation->addCommand(merge, [this, root, current, merge](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        const GitCommand unmerged{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
        self.addCommand(unmerged, [this, root, current, merge, result](ScriptedGitOperation &next, const GitResult &listResult) {
            if (listResult.succeeded() && !listResult.standardOutput.isEmpty())
                return; // files to decide about: the UI takes over from here
            const UserFacingError error = GitErrorTranslator::translate(merge, result);
            addUnsetConfigSteps(next, root, QStringLiteral("bringinversion"));
            addAutoBringBackSteps(next, root, current, false);
            next.addAction([error](ScriptedGitOperation &last) { last.failWith(error); });
        });
    });

    // Finished without needing decisions: tidy up and give the unsaved work back.
    operation->addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                      QStringLiteral("MERGE_HEAD")},
                                     root},
                          [this, root, current](ScriptedGitOperation &self, const GitResult &result) {
                              if (result.succeeded())
                                  return; // still waiting for decisions
                              addUnsetConfigSteps(self, root, QStringLiteral("bringinversion"));
                              addAutoBringBackSteps(self, root, current, true);
                          });
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Files two sides changed ----

GitOperation *GitService::resolveConflict(const QString &path, ConflictChoice choice)
{
    auto *operation = newOperation(tr("Keeping your choice"));
    const QString root = m_state->root();
    auto stages = std::make_shared<QSet<int>>();
    // While syncing, git replays your snapshots onto the online ones, so git's "ours" (stage 2) is the
    // online side and "theirs" (stage 3) is yours.
    const bool yoursIsStage3 = m_state->status().replaying;
    const RepoStatus &status = m_state->status();
    const QString otherSide = !status.syncVersion.isEmpty()      ? tr("online copy")
                            : !status.pendingBringBack.isEmpty() ? tr("put-aside work")
                            : !status.bringInVersion.isEmpty()   ? tr("from %1").arg(status.bringInVersion)
                                                                 : tr("other version");

    GitCommand list = literalPathCommand(root, {QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, path);
    list.readOnly = true;
    operation->addCommand(list, [list, stages](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(list, result);
        else
            *stages = parseStages(result.standardOutput);
    });

    operation->addAction([root, path, choice, stages, yoursIsStage3, otherSide](ScriptedGitOperation &self) {
        if (stages->isEmpty() && choice != ConflictChoice::EditedByHand) {
            self.failWith(notAllowed(text("Already decided"), text("This file doesn't need a decision anymore.")));
            return;
        }
        const QString absolute = PathUtils::absolutePath(root, path);
        const auto markDecided = [root, path, absolute](ScriptedGitOperation &op) {
            op.addAction([root, path, absolute](ScriptedGitOperation &op2) {
                if (QFile::exists(absolute))
                    op2.addCommand(literalPathCommand(root, {QStringLiteral("add")}, path));
                else
                    op2.addCommand(literalPathCommand(root, {QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("--cached"),
                                                             QStringLiteral("--ignore-unmatch")}, path));
            });
        };

        switch (choice) {
        case ConflictChoice::Mine:
        case ConflictChoice::Theirs: {
            const bool gitOurs = (choice == ConflictChoice::Mine) != yoursIsStage3;
            if (stages->contains(gitOurs ? 2 : 3)) {
                self.addCommand(literalPathCommand(root, {QStringLiteral("checkout"), gitOurs ? QStringLiteral("--ours") : QStringLiteral("--theirs")}, path));
            } else {
                // That side deleted the file: keeping it means the file goes away.
                self.addAction([absolute](ScriptedGitOperation &) { QFile::remove(absolute); });
            }
            markDecided(self);
            return;
        }
        case ConflictChoice::Both: {
            if (!stages->contains(2) || !stages->contains(3)) {
                self.failWith(notAllowed(text("Can't keep both here"),
                                         text("One side deleted this file, so there is only one version to keep.")));
                return;
            }
            auto blobs = std::make_shared<QList<QByteArray>>(QList<QByteArray>(3));
            for (int stage = 1; stage <= 3; ++stage) {
                const GitCommand blob{{QStringLiteral("cat-file"), QStringLiteral("blob"),
                                       QStringLiteral(":%1:").arg(stage) + path},
                                      root};
                self.addCommand(blob, [blobs, stage](ScriptedGitOperation &, const GitResult &result) {
                    if (result.succeeded())
                        (*blobs)[stage - 1] = result.standardOutput;
                });
            }
            auto tempDir = std::make_shared<QTemporaryDir>();
            self.addAction([root, absolute, blobs, tempDir, yoursIsStage3](ScriptedGitOperation &op) {
                if (looksBinary(blobs->at(1)) || looksBinary(blobs->at(2))) {
                    op.failWith(notAllowed(text("Can't keep both here"),
                                           text("Both versions can only be combined for text files."),
                                           text("Keep yours or theirs instead.")));
                    return;
                }
                QStringList files;
                for (const char *name : {"base", "mine", "theirs"})
                    files.append(tempDir->filePath(QString::fromLatin1(name)));
                for (int i = 0; i < 3; ++i) {
                    QFile file(files[i]);
                    if (!tempDir->isValid() || !file.open(QIODevice::WriteOnly) || file.write(blobs->at(i)) < 0) {
                        op.failWith(notAllowed(text("Couldn't combine the file"), text("GitEase couldn't write a temporary file.")));
                        return;
                    }
                }
                // Yours first, then theirs.
                const GitCommand combine{{QStringLiteral("merge-file"), QStringLiteral("-p"), QStringLiteral("--union"),
                                          yoursIsStage3 ? files[2] : files[1], files[0], yoursIsStage3 ? files[1] : files[2]},
                                         root};
                op.addCommand(combine, [absolute, tempDir, combine](ScriptedGitOperation &op2, const GitResult &result) {
                    // The exit code counts leftover clashes (0 with --union); above 127 means git failed.
                    if (!result.started || result.crashed || result.exitCode > 127) {
                        op2.failWith(combine, result);
                        return;
                    }
                    QFile out(absolute);
                    if (!out.open(QIODevice::WriteOnly) || out.write(result.standardOutput) < 0) {
                        op2.failWith(UserFacingError{UserFacingError::Kind::FileInUse, text("A file is in use"),
                                                     text("The combined file couldn't be written."),
                                                     text("Close the program using this file and try again."), out.errorString()});
                    }
                });
            });
            markDecided(self);
            return;
        }
        case ConflictChoice::BothFiles: {
            const int yoursStage = yoursIsStage3 ? 3 : 2;
            const int theirsStage = yoursIsStage3 ? 2 : 3;
            if (!stages->contains(yoursStage) || !stages->contains(theirsStage)) {
                self.failWith(notAllowed(text("Can't keep both here"),
                                         text("One side deleted this file, so there is only one version to keep.")));
                return;
            }
            // A free name next to the file: "cover (online copy).psd", "cover (online copy 2).psd", ...
            const QFileInfo info(path);
            const QString folder = info.path() == QLatin1StringView(".") ? QString() : info.path() + QLatin1Char('/');
            const QString suffix = info.completeSuffix().isEmpty() ? QString() : QLatin1Char('.') + info.completeSuffix();
            QString copyPath;
            for (int n = 1;; ++n) {
                const QString label = n == 1 ? otherSide : QStringLiteral("%1 %2").arg(otherSide).arg(n);
                copyPath = QStringLiteral("%1%2 (%3)%4").arg(folder, info.baseName(), label, suffix);
                if (!QFileInfo::exists(PathUtils::absolutePath(root, copyPath)))
                    break;
            }
            const QString copyAbsolute = PathUtils::absolutePath(root, copyPath);
            const GitCommand theirsBlob{{QStringLiteral("cat-file"), QStringLiteral("blob"), QStringLiteral(":%1:").arg(theirsStage) + path}, root};
            self.addCommand(theirsBlob, [copyAbsolute, theirsBlob](ScriptedGitOperation &op, const GitResult &result) {
                if (!result.succeeded()) {
                    op.failWith(theirsBlob, result);
                    return;
                }
                QFile out(copyAbsolute);
                if (!out.open(QIODevice::WriteOnly) || out.write(result.standardOutput) != result.standardOutput.size()) {
                    op.failWith(UserFacingError{UserFacingError::Kind::FileInUse, text("A file couldn't be written"),
                                                text("The copy of the other version couldn't be saved."),
                                                text("Close the program using this file and try again."), out.errorString()});
                }
            });
            self.addCommand(literalPathCommand(root, {QStringLiteral("checkout"), yoursIsStage3 ? QStringLiteral("--theirs") : QStringLiteral("--ours")}, path));
            markDecided(self);
            self.addCommand(literalPathCommand(root, {QStringLiteral("add")}, copyPath));
            return;
        }
        case ConflictChoice::EditedByHand: {
            QFile file(absolute);
            if (file.open(QIODevice::ReadOnly) && hasConflictMarkers(file.read(8 * 1024 * 1024))) {
                self.failWith(notAllowed(text("This file still has both versions marked in it"),
                                         text("Lines starting with <<<<<<< and >>>>>>> show where the two versions differ."),
                                         text("Edit the file so only the text you want remains, save it, then try again.")));
                return;
            }
            markDecided(self);
            return;
        }
        }
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::finishDecisions()
{
    const QString description = tr("Finishing");
    const RepoStatus &status = m_state->status();
    if (status.hasConflicts()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Some files still need a decision"),
            tr("Choose what to keep for every file marked \"Both changed\" first."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool syncPending = !status.syncVersion.isEmpty();
    if (status.replaying) {
        addContinueReplaySteps(*operation, root, status.versionName, syncPending);
    } else if (status.merging && syncPending) {
        addIdentityCheckSteps(*operation, root);
        addCommitAllSteps(*operation, root, tr("Brought in online changes"));
        addPushSteps(*operation, root, status.syncVersion, true);
    } else if (status.merging) {
        addIdentityCheckSteps(*operation, root);
        addCommitAllSteps(*operation, root,
                          status.bringInVersion.isEmpty() ? tr("Brought in changes") : tr("Brought in %1").arg(status.bringInVersion));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringinversion"));
        addAutoBringBackSteps(*operation, root, status.versionName, true);
    } else if (!status.pendingBringBack.isEmpty()) {
        // The kept work is fully back in the folder now; it no longer needs to be kept.
        operation->addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("-q")}));
        operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), status.pendingBringBack}),
                              [](ScriptedGitOperation &, const GitResult &) {});
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackpending"));
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::cancelDecisions()
{
    const RepoStatus &status = m_state->status();
    auto *operation = newOperation(tr("Going back"));
    const QString root = m_state->root();
    if (status.replaying || (status.merging && !status.syncVersion.isEmpty())) {
        // Everything goes back to exactly how it was before syncing; the downloaded snapshots stay
        // downloaded (they're just not combined with yours yet).
        operation->addCommand(writeCommand(root, {status.replaying ? QStringLiteral("rebase") : QStringLiteral("merge"),
                                                  QStringLiteral("--abort")}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("syncpending"));
        addAutoBringBackSteps(*operation, root, status.versionName, true);
    } else if (status.merging) {
        operation->addCommand(writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--abort")}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringinversion"));
        addAutoBringBackSteps(*operation, root, status.versionName, false);
    } else if (!status.pendingBringBack.isEmpty()) {
        // Before bringing back started, the folder matched the snapshot exactly (everything else was put
        // aside), so returning to that state only removes what the bring-back added. Backed up first anyway.
        SafetyPoints::addCreateSteps(*operation, root, QStringLiteral("cancel-bring-back"), currentVersionForKeeping());
        operation->addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--hard"), QStringLiteral("-q"), QStringLiteral("HEAD")}));
        operation->addCommand(writeCommand(root, {QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("-d"), QStringLiteral("-q")}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackpending"));
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
