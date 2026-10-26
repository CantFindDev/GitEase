#include "core/service/GitService.h"
#include "core/i18n/Localization.h"
// GitService: versions, visiting old snapshots, bringing one version into another, and deciding
// about files both sides changed.

#include "core/errors/UserFacingError.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/model/Servers.h"
#include "core/model/VersionNames.h"
#include "core/parsing/DiffParser.h"
#include "core/parsing/LogParser.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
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

// Checks that `name` is usable and its copy `branch` not taken; fails the operation otherwise.
void addNewNameChecks(ScriptedGitOperation &operation, const QString &root, const QString &name, const QString &branch)
{
    const GitCommand format{{QStringLiteral("check-ref-format"), QStringLiteral("--branch"), name}, root};
    operation.addCommand(format, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(blocked(QStringLiteral("guard_versionNameRejected"), {{QStringLiteral("name"), name}}));
        }
    });
    const GitCommand exists{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), branchRef(branch)}, root};
    operation.addCommand(exists, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded()) {
            self.failWith(blocked(QStringLiteral("guard_versionNameTaken"), {{QStringLiteral("name"), name}}));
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
    auto *operation = newOperation(L(QStringLiteral("operation.loadingVersions")));
    const QString root = m_state->root();
    const QString current = currentVersionForKeeping();
    auto versions = std::make_shared<QList<VersionInfo>>();

    const GitCommand list{{QStringLiteral("for-each-ref"),
                           QStringLiteral("--format=%(refname:short)%00%(objectname)%00%(upstream:short)"),
                           QStringLiteral("refs/heads")},
                          root};
    operation->addCommand(list, [this, list, versions, current](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(list, result);
            return;
        }
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> fields = line.split('\0');
            if (fields.size() < 3 || fields[0].isEmpty())
                continue;
            VersionInfo info;
            info.name = versionOfBranch(QString::fromUtf8(fields[0]));
            if (info.name.isEmpty())
                continue;
            info.tipId = QString::fromLatin1(fields[1]);
            info.upstream = QString::fromUtf8(fields[2]).trimmed();
            info.isCurrent = info.name == current;
            versions->append(info);
        }
    });

    const QString server = this->server();
    const GitCommand online{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:lstrip=3)%00%(objectname)"),
                             QStringLiteral("refs/remotes/") + server},
                            root};
    operation->addCommand(online, [versions, server](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> fields = line.split('\0');
            if (fields.size() < 2 || fields[0].isEmpty())
                continue;
            const QString name = QString::fromUtf8(fields[0]);
            if (name == QLatin1StringView("HEAD")
                || std::any_of(versions->cbegin(), versions->cend(), [&name](const VersionInfo &info) { return info.name == name; }))
                continue;
            VersionInfo info;
            info.name = name;
            info.tipId = QString::fromLatin1(fields[1]).trimmed();
            info.upstream = server + QLatin1Char('/') + name;
            info.onlyOnline = true;
            versions->append(info);
        }
    });

    if (m_state->status().hasFirstSnapshot()) {
        const GitCommand merged{{QStringLiteral("branch"), QStringLiteral("--merged"), QStringLiteral("HEAD"),
                                 QStringLiteral("--format=%(refname:short)")},
                                root};
        operation->addCommand(merged, [this, versions](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            QStringList names;
            for (const QString &branch : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                names.append(versionOfBranch(branch));
            for (VersionInfo &info : *versions)
                info.isMergedIntoCurrent = names.contains(info.name);
        });
        operation->addAction([this, root, versions](ScriptedGitOperation &self) {
            for (qsizetype i = 0; i < versions->size(); ++i) {
                if (versions->at(i).isCurrent)
                    continue;
                const GitCommand count{{QStringLiteral("rev-list"), QStringLiteral("--count"),
                                        QStringLiteral("HEAD..") + (versions->at(i).onlyOnline ? onlineRef(versions->at(i).name)
                                                                                                : branchRef(localBranch(versions->at(i).name)))},
                                       root};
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
    const QString description = L(QStringLiteral("operation.startingVersion"));
    const QString clean = VersionNames::fromUserText(name);
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (clean.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_newVersionNeedsName"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const RepoStatus &status = m_state->status();
    addNewNameChecks(*operation, root, clean, localBranch(clean));

    QStringList args{QStringLiteral("switch"), QStringLiteral("-c"), localBranch(clean)};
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
    const QString description = L(QStringLiteral("operation.switchingVersion"));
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

    addAdoptPlainVersionSteps(*operation, root, name);
    const QString branch = localBranch(name);
    auto haveCopy = std::make_shared<bool>(true);
    const GitCommand exists{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), branchRef(branch)}, root};
    operation->addCommand(exists, [root, name, haveCopy, onlineCopy = onlineRef(name)](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        *haveCopy = false;
        const GitCommand online{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), onlineCopy},
                                root};
        self.addCommand(online, [name](ScriptedGitOperation &step, const GitResult &answer) {
            if (!answer.succeeded())
                step.failWith(blocked(QStringLiteral("guard_versionGone"), {{QStringLiteral("name"), name}}));
        });
    });

    const QString leaving = currentVersionForKeeping();
    const QString reason = status.detached ? QStringLiteral("visit") : QStringLiteral("switch");
    auto kept = std::make_shared<QString>();
    SafetyPoints::addPutAsideSteps(*operation, root, reason, leaving, kept);

    operation->addAction([this, root, leaving, reason, kept, name, branch, haveCopy](ScriptedGitOperation &step) {
        const GitCommand switchCommand = *haveCopy
            ? writeCommand(root, {QStringLiteral("switch"), branch})
            : writeCommand(root, {QStringLiteral("switch"), QStringLiteral("-c"), branch, QStringLiteral("--track"),
                                  server() + QLatin1Char('/') + name});
        addMoveFolderSteps(step, root, switchCommand, reason, leaving, kept, true, {});
    });
    addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    addAutoBringBackSteps(*operation, root, name, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addMoveFolderSteps(ScriptedGitOperation &operation, const QString &root, const GitCommand &move, const QString &reason,
                                    const QString &leaving, std::shared_ptr<QString> kept, bool mayRetry,
                                    std::function<void(ScriptedGitOperation &)> undo)
{
    operation.addCommand(move, [this, root, move, reason, leaving, kept, mayRetry, undo](ScriptedGitOperation &self, const GitResult &result) {
        if (result.succeeded())
            return;
        const UserFacingError error = GitErrorTranslator::changedMeanwhile(GitErrorTranslator::translate(move, result));
        // A program wrote files right after the work was put aside: keep those too, and try once more.
        if (mayRetry && error.id == QLatin1StringView("err_changedWhileSwitching")) {
            SafetyPoints::addPutAsideAgainSteps(self, root, reason, leaving, kept);
            self.addAction([this, root, move, reason, leaving, kept, undo](ScriptedGitOperation &next) {
                addMoveFolderSteps(next, root, move, reason, leaving, kept, false, undo);
            });
            return;
        }
        // Nothing moved: give the unsaved work straight back, then explain.
        if (undo)
            undo(self);
        addAutoBringBackSteps(self, root, leaving, false);
        self.addAction([error](ScriptedGitOperation &next) { next.failWith(error); });
    });
}

GitOperation *GitService::renameVersion(const QString &name, const QString &newName)
{
    const QString description = L(QStringLiteral("operation.renamingVersion"));
    const QString clean = VersionNames::fromUserText(newName);
    if (clean.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_versionNeedsName"))));
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (clean == name) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }
    addNewNameChecks(*operation, root, clean, localBranch(clean));
    addRenameSteps(*operation, root, name, clean);
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::deleteVersion(const QString &name)
{
    const QString description = L(QStringLiteral("operation.deletingVersion"));
    const RepoStatus &status = m_state->status();
    if ((name == status.versionName && !status.detached) || name == status.visitReturnVersion) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_versionInUse"), {{QStringLiteral("name"), name}})));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const GitCommand merged{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), branchRef(localBranch(name)), QStringLiteral("HEAD")}, root};
    operation->addCommand(merged, [name](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(blocked(QStringLiteral("guard_versionHasOwnSnapshots"), {{QStringLiteral("name"), name}}));
    });
    const GitCommand remove = writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-D"), localBranch(name)});
    operation->addCommand(remove, [remove](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(remove, result);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Visiting old snapshots ----

GitOperation *GitService::visitSnapshot(const Snapshot &snapshot)
{
    const QString description = L(QStringLiteral("operation.visitingSnapshot"));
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
    auto kept = std::make_shared<QString>();
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("visit"), leaving, kept);
    if (!status.isVisiting() && !leaving.isEmpty())
        addSetConfigSteps(*operation, root, QStringLiteral("visitreturn"), leaving);

    const GitCommand detach = writeCommand(root, {QStringLiteral("switch"), QStringLiteral("--detach"), snapshot.id});
    operation->addAction([this, root, leaving, kept, detach](ScriptedGitOperation &step) {
        addMoveFolderSteps(step, root, detach, QStringLiteral("visit"), leaving, kept, true, [root](ScriptedGitOperation &self) {
            addUnsetConfigSteps(self, root, QStringLiteral("visitreturn"));
        });
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::returnToLatest()
{
    const QString description = L(QStringLiteral("operation.returningToLatest"));
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));

    const QString target = status.visitReturnVersion;
    if (status.isVisiting() && target.isEmpty()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noVersionToReturnTo"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    if (!status.isVisiting()) {
        addStatusSteps(*operation);
        return enqueue(operation);
    }

    // Anything edited while visiting is kept on the old snapshot, never brought back automatically.
    SafetyPoints::addPutAsideSteps(*operation, root, QStringLiteral("visit-edits"), QString());
    operation->addCommand(writeCommand(root, {QStringLiteral("switch"), localBranch(target)}));
    addUnsetConfigSteps(*operation, root, QStringLiteral("visitreturn"));
    addAutoBringBackSteps(*operation, root, target, false);
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Bringing another version in ----

QString GitService::addBringInSourceSteps(ScriptedGitOperation &operation, const QString &root, const QString &source)
{
    const Servers::BringInSource from = Servers::splitSource(source);
    if (from.remote.isEmpty()) {
        addAdoptPlainVersionSteps(operation, root, source);
        return branchRef(localBranch(source));
    }
    // What that server has now; without a connection, what was last seen of it.
    operation.addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--quiet"), from.remote}),
                         [](ScriptedGitOperation &, const GitResult &) {});
    const QString ref = QStringLiteral("refs/remotes/%1/").arg(from.remote) + from.version;
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), ref}, root},
                         [from](ScriptedGitOperation &self, const GitResult &result) {
                             if (!result.succeeded())
                                 self.failWith(blocked(QStringLiteral("guard_versionGone"), {{QStringLiteral("name"), from.version}}));
                         });
    return ref;
}

void GitService::addChooseBringInWaySteps(ScriptedGitOperation &operation, const QString &root, const QString &ref,
                                          std::shared_ptr<BringInWay> way)
{
    *way = BringInWay::Join;
    const auto count = [](const GitResult &result) { return QString::fromLatin1(result.standardOutput).trimmed().toInt(); };
    const GitCommand sides{{QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"),
                            ref + QStringLiteral("...HEAD")}, root};
    operation.addCommand(sides, [root, ref, way, count](ScriptedGitOperation &self, const GitResult &result) {
        const QList<QByteArray> fields = result.standardOutput.simplified().split(' ');
        if (!result.succeeded() || fields.size() != 2)
            return;
        const int incoming = fields.at(0).toInt();
        const int own = fields.at(1).toInt();
        if (chooseBringInWay(incoming, own, 0, 0) == BringInWay::MoveAhead) {
            *way = BringInWay::MoveAhead;
            return;
        }
        // Own snapshots online, or in any other version on this computer, are not this version's alone.
        self.addCommand(GitCommand{{QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("HEAD")}, root},
                        [root, ref, way, count, incoming, own](ScriptedGitOperation &step, const GitResult &head) {
            if (!head.succeeded())
                return;
            const GitCommand unshared{{QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD"), QStringLiteral("--not"), ref,
                                       QStringLiteral("--remotes"), QStringLiteral("--exclude=") + firstLine(head.standardOutput),
                                       QStringLiteral("--glob=refs/heads")}, root};
            step.addCommand(unshared, [root, ref, way, count, incoming, own](ScriptedGitOperation &next, const GitResult &mine) {
                if (!mine.succeeded())
                    return;
                const int ownUnshared = count(mine);
                const GitCommand joins{{QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("--count"),
                                        ref + QStringLiteral("..HEAD")}, root};
                next.addCommand(joins, [way, count, incoming, own, ownUnshared](ScriptedGitOperation &, const GitResult &merges) {
                    if (merges.succeeded())
                        *way = chooseBringInWay(incoming, own, ownUnshared, count(merges));
                });
            });
        });
    });
}

void GitService::addServerLabelSteps(ScriptedGitOperation &operation, const QString &root, const Servers::BringInSource &source,
                                     std::shared_ptr<QString> shown)
{
    auto servers = std::make_shared<QList<ServerInfo>>();
    addLoadServersSteps(operation, root, servers);
    operation.addAction([source, servers, shown](ScriptedGitOperation &) {
        for (const ServerInfo &server : std::as_const(*servers)) {
            if (server.remote == source.remote)
                *shown = L(QStringLiteral("servers.versionOnServer"), {{QStringLiteral("server"), server.label}, {QStringLiteral("version"), source.version}});
        }
    });
}

GitOperation *GitService::previewBringIn(const QString &version, std::function<void(const BringInPreview &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.previewingBringIn")));
    const QString root = m_state->root();
    auto preview = std::make_shared<BringInPreview>();
    preview->version = version;
    const QString ref = addBringInSourceSteps(*operation, root, version);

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
    auto way = std::make_shared<BringInWay>(BringInWay::Join);
    addChooseBringInWaySteps(*operation, root, ref, way);
    operation->addAction([preview, way](ScriptedGitOperation &) { preview->way = *way; });
    operation->addCommand(GitCommand{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), ref, QStringLiteral("HEAD")}, root},
                          [preview](ScriptedGitOperation &, const GitResult &result) { preview->alreadyIncluded = result.succeeded(); });

    operation->addAction([preview, onResult](ScriptedGitOperation &) { onResult(*preview); });
    return enqueue(operation);
}

GitOperation *GitService::bringInVersion(const QString &version)
{
    const QString description = L(QStringLiteral("operation.bringingIn"), {{QStringLiteral("version"), version}});
    const RepoStatus &status = m_state->status();
    if (const auto blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (const auto blocked = blockedBeforeFirstSnapshot())
        return enqueue(blockedOperation(description, *blocked));
    if (status.isVisiting()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeBringingIn"))));
    }
    const Servers::BringInSource source = Servers::splitSource(version);
    if (source.remote.isEmpty() && version == status.versionName)
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_bringInItself"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString current = status.versionName;
    const QString ref = addBringInSourceSteps(*operation, root, version);
    // Another server's version is named after it: "GitLab's main" (docs/14); this server's own
    // online copy (docs/17 TA-5) is just "main".
    auto shown = std::make_shared<QString>(source.version);
    if (!source.remote.isEmpty() && source.remote != server())
        addServerLabelSteps(*operation, root, source, shown);

    auto message = std::make_shared<QString>();
    operation->addAction([shown, message](ScriptedGitOperation &) {
        *message = L(QStringLiteral("snapshotMessage.broughtInVersion"), {{QStringLiteral("version"), *shown}});
    });
    auto waiting = std::make_shared<bool>(false);
    addBringInRefSteps(*operation, root, ref, shown, message, current, waiting, QStringLiteral("bring-in"));

    // Finished without needing decisions: give the unsaved work back.
    operation->addAction([this, root, current, waiting](ScriptedGitOperation &self) {
        if (!*waiting)
            addAutoBringBackSteps(self, root, current, true);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

void GitService::addBringInRefSteps(ScriptedGitOperation &operation, const QString &root, const QString &ref,
                                    std::shared_ptr<QString> shown, std::shared_ptr<QString> message, const QString &current,
                                    std::shared_ptr<bool> waiting, const QString &putAsideReason)
{
    // Moving straight ahead needs no new snapshot (and no name). Snapshots of your own that nobody else
    // has yet go after the incoming ones, like Sync does; otherwise one "brought in" snapshot is made.
    auto way = std::make_shared<BringInWay>(BringInWay::Join);
    addChooseBringInWaySteps(operation, root, ref, way);
    operation.addAction([root, way](ScriptedGitOperation &self) {
        if (*way != BringInWay::MoveAhead)
            addIdentityCheckSteps(self, root);
    });
    if (!putAsideReason.isEmpty())
        SafetyPoints::addPutAsideSteps(operation, root, putAsideReason, current);

    // Something went wrong that no decision can fix: put everything back and say what happened.
    const auto stop = [this, root, current](ScriptedGitOperation &next, const UserFacingError &error) {
        addUnsetConfigSteps(next, root, QStringLiteral("bringinversion"));
        addUnsetConfigSteps(next, root, QStringLiteral("lineuppending"));
        addAutoBringBackSteps(next, root, current, true);
        next.addAction([error](ScriptedGitOperation &last) { last.failWith(error); });
    };

    operation.addAction([root, ref, current, shown, message, way, waiting, stop](ScriptedGitOperation &step) {
        *waiting = false;
        addSetConfigSteps(step, root, QStringLiteral("bringinversion"), *shown);

        if (*way == BringInWay::PutOnTop) {
            // Keep a pointer to exactly what was there before, just in case.
            const QString backupRef = QStringLiteral("refs/gitease/before-bring-in/%1-%2")
                                          .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")), current);
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), backupRef, QStringLiteral("HEAD")}));
            const GitCommand replay = writeCommand(root, {QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"),
                                                          QStringLiteral("-c"), QStringLiteral("rebase.updateRefs=false"),
                                                          QStringLiteral("rebase"), ref});
            step.addCommand(replay, [root, replay, waiting, stop](ScriptedGitOperation &self, const GitResult &result) {
                if (result.succeeded())
                    return;
                const GitCommand unmerged{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
                self.addCommand(unmerged, [root, replay, result, waiting, stop](ScriptedGitOperation &next, const GitResult &list) {
                    if (list.succeeded() && !list.standardOutput.isEmpty()) {
                        *waiting = true; // files to decide about: the UI takes over, Finish replays the rest
                        return;
                    }
                    next.addCommand(writeCommand(root, {QStringLiteral("rebase"), QStringLiteral("--abort")}),
                                    [](ScriptedGitOperation &, const GitResult &) {});
                    stop(next, GitErrorTranslator::translate(replay, result));
                });
            });
        } else {
            GitCommand merge = writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--ff"), QStringLiteral("--no-edit"),
                                                   QStringLiteral("-m"), *message, ref});
            merge.extraEnvironment.insert(QStringLiteral("GIT_MERGE_AUTOEDIT"), QStringLiteral("no"));
            step.addCommand(merge, [root, merge, waiting, stop](ScriptedGitOperation &self, const GitResult &result) {
                if (result.succeeded())
                    return;
                const GitCommand unmerged{{QStringLiteral("ls-files"), QStringLiteral("-u"), QStringLiteral("-z")}, root};
                self.addCommand(unmerged, [merge, result, waiting, stop](ScriptedGitOperation &next, const GitResult &listResult) {
                    if (listResult.succeeded() && !listResult.standardOutput.isEmpty()) {
                        *waiting = true; // files to decide about: the UI takes over from here
                        return;
                    }
                    stop(next, GitErrorTranslator::translate(merge, result));
                });
            });
        }
    });

    operation.addAction([root, waiting](ScriptedGitOperation &self) {
        if (!*waiting)
            addUnsetConfigSteps(self, root, QStringLiteral("bringinversion"));
    });
}

// ---- Files two sides changed ----

GitOperation *GitService::resolveConflict(const QString &path, ConflictChoice choice)
{
    auto *operation = newOperation(L(QStringLiteral("operation.keepingChoice")));
    const QString root = m_state->root();
    auto stages = std::make_shared<QSet<int>>();
    // While syncing, git replays your snapshots onto the online ones, so git's "ours" (stage 2) is the
    // online side and "theirs" (stage 3) is yours.
    const bool yoursIsStage3 = m_state->status().replaying;
    const RepoStatus &status = m_state->status();
    const QString otherSide = !status.syncVersion.isEmpty()      ? L(QStringLiteral("conflict.side.onlineCopy"))
                            : !status.pendingBringBack.isEmpty() ? L(QStringLiteral("conflict.side.putAside"))
                            : !status.bringInVersion.isEmpty()   ? L(QStringLiteral("conflict.side.fromVersion"), {{QStringLiteral("version"), status.bringInVersion}})
                                                                 : L(QStringLiteral("conflict.side.otherVersion"));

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
            self.failWith(blocked(QStringLiteral("guard_alreadyDecided")));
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
                self.failWith(blocked(QStringLiteral("guard_keepBothOneSideDeleted")));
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
                    op.failWith(blocked(QStringLiteral("guard_keepBothTextOnly")));
                    return;
                }
                QStringList files;
                for (const char *name : {"base", "mine", "theirs"})
                    files.append(tempDir->filePath(QString::fromLatin1(name)));
                for (int i = 0; i < 3; ++i) {
                    QFile file(files[i]);
                    if (!tempDir->isValid() || !file.open(QIODevice::WriteOnly) || file.write(blobs->at(i)) < 0) {
                        op.failWith(blocked(QStringLiteral("guard_combineTempFileFailed")));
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
                        op2.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_combinedFileNotWritten"), {}, out.errorString()));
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
                self.failWith(blocked(QStringLiteral("guard_keepBothOneSideDeleted")));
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
                    op.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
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
                self.failWith(blocked(QStringLiteral("guard_conflictMarkersLeft")));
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
    const QString description = L(QStringLiteral("operation.finishing"));
    const RepoStatus &status = m_state->status();
    if (status.hasConflicts()) {
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decisionsStillOpen"))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool syncPending = !status.syncVersion.isEmpty();
    if (status.replaying) {
        addContinueReplaySteps(*operation, root, status.versionName, syncPending);
    } else if (status.merging && syncPending) {
        addIdentityCheckSteps(*operation, root);
        addCommitAllSteps(*operation, root, L(QStringLiteral("snapshotMessage.broughtInOnline")));
        addPushSteps(*operation, root, status.syncVersion, true);
    } else if (status.merging) {
        addIdentityCheckSteps(*operation, root);
        const LineUpPlan lineUp = LineUpPlan::fromText(status.lineUpPending);
        const QString message = status.bringInVersion.isEmpty() ? L(QStringLiteral("console.risk.broughtChanges"))
                              : status.bringInVersion == status.versionName && !lineUp.isEmpty()
                                  ? L(QStringLiteral("snapshotMessage.broughtInOnline"))
                                  : L(QStringLiteral("snapshotMessage.broughtInVersion"), {{QStringLiteral("version"), status.bringInVersion}});
        addCommitAllSteps(*operation, root, message);
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringinversion"));
        if (!lineUp.isEmpty())
            addLineUpNextSteps(*operation, root, status.versionName, std::make_shared<LineUpPlan>(lineUp)); // carry on lining up
        else
            addAutoBringBackSteps(*operation, root, status.versionName, true);
    } else if (!status.pendingBringBack.isEmpty()) {
        // What was brought back is in the folder now; the entry keeps only what was not chosen.
        operation->addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("-q")}));
        const QString entryRef = status.pendingBringBack;
        auto from = std::make_shared<QString>();
        operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("gitease.bringbackfrom")}, root},
                              [from](ScriptedGitOperation &, const GitResult &result) { *from = firstLine(result.standardOutput); });
        const GitCommand rest{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), QString::fromLatin1(kBringBackRest)}, root};
        operation->addCommand(rest, [root, entryRef, from](ScriptedGitOperation &step, const GitResult &result) {
            QStringList arguments{QStringLiteral("update-ref")};
            if (result.succeeded())
                arguments << entryRef << firstLine(result.standardOutput);
            else
                arguments << QStringLiteral("-d") << entryRef;
            if (!from->isEmpty())
                arguments << *from;
            step.addCommand(writeCommand(root, arguments), [](ScriptedGitOperation &, const GitResult &) {});
        });
        for (const char *pending : {kBringBackRest, kBringBackBefore})
            operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), QString::fromLatin1(pending)}),
                                  [](ScriptedGitOperation &, const GitResult &) {});
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackpending"));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackfrom"));
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::cancelDecisions()
{
    const RepoStatus &status = m_state->status();
    auto *operation = newOperation(L(QStringLiteral("console.risk.goingBack")));
    const QString root = m_state->root();
    if (status.replaying || (status.merging && !status.syncVersion.isEmpty())) {
        // Everything goes back to exactly how it was before syncing; the downloaded snapshots stay
        // downloaded (they're just not combined with yours yet).
        operation->addCommand(writeCommand(root, {status.replaying ? QStringLiteral("rebase") : QStringLiteral("merge"),
                                                  QStringLiteral("--abort")}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("syncpending"));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringinversion"));
        addUnsetConfigSteps(*operation, root, QStringLiteral("lineuppending"));
        addAutoBringBackSteps(*operation, root, status.versionName, true);
    } else if (status.merging) {
        // Lining up: what was already brought in stays, the rest is not done.
        operation->addCommand(writeCommand(root, {QStringLiteral("merge"), QStringLiteral("--abort")}));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringinversion"));
        addUnsetConfigSteps(*operation, root, QStringLiteral("lineuppending"));
        addAutoBringBackSteps(*operation, root, status.versionName, !status.lineUpPending.isEmpty());
    } else if (!status.pendingBringBack.isEmpty()) {
        // The folder goes back to exactly how it was before the bring-back started: the snapshot, plus
        // whatever was unsaved then (kept under kBringBackBefore). Backed up first anyway.
        addCreateBackupSteps(*operation, root, QStringLiteral("cancel-bring-back"), currentVersionForKeeping());
        operation->addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--hard"), QStringLiteral("-q"), QStringLiteral("HEAD")}));
        operation->addCommand(writeCommand(root, {QStringLiteral("clean"), QStringLiteral("-f"), QStringLiteral("-d"), QStringLiteral("-q")}));
        const GitCommand before{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), QString::fromLatin1(kBringBackBefore)}, root};
        operation->addCommand(before, [root](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded())
                return;
            step.addCommand(writeCommand(root, {QStringLiteral("stash"), QStringLiteral("apply"), firstLine(result.standardOutput)}));
            step.addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("-q")}));
        });
        for (const char *pending : {kBringBackRest, kBringBackBefore})
            operation->addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), QString::fromLatin1(pending)}),
                                  [](ScriptedGitOperation &, const GitResult &) {});
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackpending"));
        addUnsetConfigSteps(*operation, root, QStringLiteral("bringbackfrom"));
    }
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
