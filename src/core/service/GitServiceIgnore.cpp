#include "core/service/GitService.h"
// GitService: leaving files out of the project (.gitignore) and bringing them back, no longer keeping
// saved ones, and the team's own snapshot tags in .gitease/config.json.

#include "core/errors/UserFacingError.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/lfs/IgnoreList.h"
#include "core/lfs/IgnoreTemplates.h"
#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/model/SnapshotTags.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

/// The ignore list GitEase writes: the one at the top of the project.
QString ignoreFile()
{
    return QStringLiteral(".gitignore");
}

/// The paths in NUL-separated `ls-files -z` output.
QStringList zeroSeparated(const QByteArray &output)
{
    QStringList paths;
    for (const QByteArray &part : output.split('\0')) {
        if (!part.isEmpty())
            paths.append(QString::fromUtf8(part));
    }
    return paths;
}

/// `ls-files` limited to what `lines` match; `saved` picks files in snapshots, otherwise new ones.
GitCommand matchingFiles(const QString &root, const QStringList &lines, bool saved)
{
    QStringList arguments{QStringLiteral("ls-files"), QStringLiteral("-z"),
                          saved ? QStringLiteral("--cached") : QStringLiteral("--others"), QStringLiteral("--ignored")};
    for (const QString &line : lines)
        arguments.append(QStringLiteral("--exclude=") + line);
    return GitCommand{arguments, root};
}

/// `update-index` taking `paths` out of the list of files kept, leaving them on disk.
GitCommand forgetFromIndex(const QString &root, const QStringList &paths, const QMap<QString, QString> &environment)
{
    GitCommand command = writeCommand(root, {QStringLiteral("update-index"), QStringLiteral("-z"),
                                             QStringLiteral("--force-remove"), QStringLiteral("--stdin")});
    command.extraEnvironment.insert(environment);
    for (const QString &path : paths) {
        command.standardInput += path.toUtf8();
        command.standardInput += '\0';
    }
    return command;
}

} // namespace

GitOperation *GitService::previewIgnore(const QString &line, std::function<void(const IgnorePreview &)> onResult)
{
    const QString description = L(QStringLiteral("operation.checkingLeaveOut"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectToLeaveOut"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto preview = std::make_shared<IgnorePreview>();
    auto matchingNew = std::make_shared<QStringList>();

    const GitCommand saved = matchingFiles(root, {line}, true);
    operation->addCommand(saved, [preview, saved](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(saved, result);
            return;
        }
        preview->saved = zeroSeparated(result.standardOutput);
    });
    const GitCommand fresh = matchingFiles(root, {line}, false);
    operation->addCommand(fresh, [matchingNew, fresh](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(fresh, result);
            return;
        }
        *matchingNew = zeroSeparated(result.standardOutput);
    });
    const GitCommand shown{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--others"),
                            QStringLiteral("--exclude-standard")},
                           root};
    operation->addCommand(shown, [preview, matchingNew, shown](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(shown, result);
            return;
        }
        const QStringList visible = zeroSeparated(result.standardOutput);
        const QSet<QString> visibleSet(visible.cbegin(), visible.cend());
        preview->newFiles = static_cast<int>(std::count_if(matchingNew->cbegin(), matchingNew->cend(),
                                                           [&visibleSet](const QString &path) { return visibleSet.contains(path); }));
    });
    operation->addAction([preview, onResult](ScriptedGitOperation &) { onResult(*preview); });
    return enqueue(operation);
}

GitOperation *GitService::ignorePath(const QString &line, bool stopKeeping)
{
    return leaveOut({line}, stopKeeping, L(QStringLiteral("snapshotMessage.leftOut"), {{QStringLiteral("line"), line}}),
                    L(QStringLiteral("snapshotMessage.leftOutAndForgot"), {{QStringLiteral("line"), line}}));
}

GitOperation *GitService::applyIgnoreTemplate(const QString &templateId)
{
    const IgnoreTemplate *chosen = IgnoreTemplates::find(templateId);
    QByteArray current;
    if (m_state->isOpen()) {
        QFile file(PathUtils::absolutePath(m_state->root(), ignoreFile()));
        if (file.open(QIODevice::ReadOnly))
            current = file.readAll();
    }
    const QStringList lines = chosen ? IgnoreTemplates::missingLines(*chosen, current) : QStringList();
    const QString kind = L(QStringLiteral("ignoreTemplates.") + templateId);
    const QString message = L(QStringLiteral("snapshotMessage.leftOutKind"), {{QStringLiteral("kind"), kind}});
    return leaveOut(lines, false, message, message);
}

// The snapshot is built in a separate list of staged files (GIT_INDEX_FILE), so whatever is staged
// in the real one stays as it is and files no longer kept are not added straight back by a pathspec.
GitOperation *GitService::stopLeavingOut(const QStringList &lines)
{
    const QString message = lines.size() == 1
        ? L(QStringLiteral("snapshotMessage.noLongerLeftOut"), {{QStringLiteral("line"), lines.constFirst()}})
        : L(QStringLiteral("snapshotMessage.noLongerLeftOutMany"), {{QStringLiteral("count"), lines.size()}});
    return leaveOut({}, false, message, message, lines);
}

GitOperation *GitService::leaveOut(const QStringList &lines, bool stopKeeping, const QString &message,
                                   const QString &messageWhenForgetting, const QStringList &remove)
{
    const QString description = L(QStringLiteral("operation.leavingOut"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectToLeaveOut"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (m_state->status().isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeLeavingOut"))));
    if (remove.isEmpty() && std::all_of(lines.cbegin(), lines.cend(), [](const QString &line) { return line.trimmed().isEmpty(); }))
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_nothingToLeaveOut"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();
    const QString indexPath = QDir(m_state->localFolder()).filePath(QStringLiteral("leave-out-index"));
    const QMap<QString, QString> separateIndex{{QStringLiteral("GIT_INDEX_FILE"), indexPath}};
    auto forgotten = std::make_shared<QStringList>();

    addIdentityCheckSteps(*operation, root);

    if (stopKeeping) {
        const GitCommand saved = matchingFiles(root, lines, true);
        operation->addCommand(saved, [forgotten, saved](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded()) {
                self.failWith(saved, result);
                return;
            }
            *forgotten = zeroSeparated(result.standardOutput);
        });
    }

    operation->addAction([root, lines, remove, indexPath](ScriptedGitOperation &self) {
        QFile file(PathUtils::absolutePath(root, ignoreFile()));
        QByteArray before;
        if (file.exists()) {
            if (!file.open(QIODevice::ReadOnly)) {
                self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_leaveOutListNotSaved"), {}, file.errorString()));
                return;
            }
            before = file.readAll();
            file.close();
        }
        const QByteArray after = IgnoreList::updated(before, lines, remove);
        if (after != before) {
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(after) < 0) {
                self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_leaveOutListNotSaved"), {}, file.errorString()));
                return;
            }
            file.close();
        }
        QDir().mkpath(QFileInfo(indexPath).path());
        QFile::remove(indexPath);
    });

    GitCommand readTree = writeCommand(root, hasSnapshot ? QStringList{QStringLiteral("read-tree"), QStringLiteral("HEAD")}
                                                         : QStringList{QStringLiteral("read-tree"), QStringLiteral("--empty")});
    readTree.extraEnvironment.insert(separateIndex);
    operation->addCommand(readTree);
    operation->addAction([root, forgotten, separateIndex](ScriptedGitOperation &self) {
        if (!forgotten->isEmpty())
            self.addCommand(forgetFromIndex(root, *forgotten, separateIndex));
    });
    GitCommand addList = addOwnFilesCommand(root, {ignoreFile()});
    addList.extraEnvironment.insert(separateIndex);
    operation->addCommand(addList);

    auto hasChange = std::make_shared<bool>(!hasSnapshot);
    if (hasSnapshot) {
        GitCommand compare = writeCommand(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"),
                                                 QStringLiteral("HEAD")});
        compare.extraEnvironment.insert(separateIndex);
        operation->addCommand(compare, [hasChange](ScriptedGitOperation &, const GitResult &result) {
            *hasChange = result.started && !result.crashed && result.exitCode == 1;
        });
    }

    operation->addAction([this, root, message, messageWhenForgetting, forgotten, separateIndex, hasChange, indexPath](ScriptedGitOperation &self) {
        if (*hasChange) {
            addSaveIntoLatestSteps(self, root, forgotten->isEmpty() ? message : messageWhenForgetting, separateIndex);
            if (!forgotten->isEmpty())
                self.addCommand(forgetFromIndex(root, *forgotten, {}));
            self.addCommand(addOwnFilesCommand(root, {ignoreFile()}));
        }
        self.addAction([indexPath](ScriptedGitOperation &) { QFile::remove(indexPath); });
    });

    addStatusSteps(*operation);
    return enqueue(operation);
}

namespace {

/// What folding a change into the latest snapshot needs to know about it.
struct LatestSnapshot {
    QString id;
    QStringList parents;
    QString author;
    QString email;
    QString date;
    QString message;
    QString branch; ///< the full ref of the version it ends
    QString parentTree;
    bool foldable = false;
};

} // namespace

void GitService::addSaveIntoLatestSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                                        const QMap<QString, QString> &environment)
{
    auto latest = std::make_shared<LatestSnapshot>();
    auto tree = std::make_shared<QString>();
    GitCommand writeTree = writeCommand(root, {QStringLiteral("write-tree")});
    writeTree.extraEnvironment.insert(environment);
    operation.addCommand(writeTree, [tree](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded())
            *tree = firstLine(result.standardOutput);
    });
    const GitCommand head{{QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--date=raw"),
                           QStringLiteral("--format=%H%x00%P%x00%an%x00%ae%x00%ad%x00%B"), QStringLiteral("HEAD")},
                          root};
    operation.addCommand(head, [latest](ScriptedGitOperation &, const GitResult &result) {
        const QList<QByteArray> fields = result.standardOutput.split('\0');
        if (!result.succeeded() || fields.size() < 6)
            return;
        latest->id = QString::fromLatin1(fields.at(0)).trimmed();
        latest->parents = QString::fromLatin1(fields.at(1)).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        latest->author = QString::fromUtf8(fields.at(2));
        latest->email = QString::fromUtf8(fields.at(3));
        latest->date = QString::fromLatin1(fields.at(4));
        latest->message = QString::fromUtf8(fields.at(5)).trimmed();
        latest->foldable = latest->parents.size() == 1;
    });
    operation.addCommand(GitCommand{{QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("HEAD")}, root},
                         [latest](ScriptedGitOperation &, const GitResult &result) {
                             latest->branch = result.succeeded() ? firstLine(result.standardOutput) : QString();
                             latest->foldable = latest->foldable && latest->branch.startsWith(QLatin1StringView("refs/heads/"));
                         });
    operation.addAction([this, root, latest](ScriptedGitOperation &self) {
        if (!latest->foldable)
            return;
        latest->foldable = m_state->notesOn(latest->id).isEmpty() && m_state->tagsOn(latest->id).isEmpty();
        // On a server, in another version or under a tag, the snapshot stays as it is.
        const GitCommand elsewhere{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("--contains"),
                                    latest->id, QStringLiteral("refs/heads"), QStringLiteral("refs/remotes"), QStringLiteral("refs/tags")},
                                   root};
        self.addCommand(elsewhere, [latest](ScriptedGitOperation &, const GitResult &result) {
            const QStringList refs = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            latest->foldable = latest->foldable && result.succeeded() && refs == QStringList{latest->branch};
        });
        self.addAction([root, latest](ScriptedGitOperation &step) {
            if (!latest->foldable)
                return;
            step.addCommand(GitCommand{{QStringLiteral("rev-parse"), latest->parents.constFirst() + QStringLiteral("^{tree}")}, root},
                            [latest](ScriptedGitOperation &, const GitResult &result) {
                                latest->parentTree = result.succeeded() ? firstLine(result.standardOutput) : QString();
                                latest->foldable = latest->foldable && !latest->parentTree.isEmpty();
                            });
        });
    });

    operation.addAction([root, message, environment, latest, tree](ScriptedGitOperation &self) {
        if (!latest->foldable || tree->isEmpty()) {
            addCommitAllSteps(self, root, message, environment);
            return;
        }
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        QString version = latest->branch.mid(QStringLiteral("refs/heads/").size());
        version.replace(QLatin1Char('/'), QLatin1Char('-'));
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("refs/gitease/before-fold/%1-%2").arg(stamp, version),
                                            latest->id, QString()}));
        if (*tree == latest->parentTree) {
            // The change undoes everything the snapshot held, so the snapshot is taken off.
            self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-m"), QStringLiteral("GitEase: changes cancelled out"),
                                                latest->branch, latest->parents.constFirst(), latest->id}));
            return;
        }
        const QString combined = latest->message.contains(message) ? latest->message : latest->message + QStringLiteral("\n\n") + message;
        auto messageDir = std::make_shared<QTemporaryDir>();
        QFile messageFile(messageDir->filePath(QStringLiteral("message.txt")));
        if (!messageDir->isValid() || !messageFile.open(QIODevice::WriteOnly) || messageFile.write(combined.toUtf8()) < 0) {
            self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_snapshotMessageNotWritten"), {}, messageFile.errorString()));
            return;
        }
        messageFile.close();
        GitCommand commit = writeCommand(root, {QStringLiteral("commit-tree"), *tree, QStringLiteral("-p"), latest->parents.constFirst(),
                                                QStringLiteral("-F"), messageFile.fileName()});
        commit.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_NAME"), latest->author);
        commit.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_EMAIL"), latest->email);
        commit.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_DATE"), latest->date);
        // Capturing messageDir keeps the message file alive until git has read it.
        self.addCommand(commit, [root, latest, commit, messageDir](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded()) {
                step.failWith(commit, result);
                return;
            }
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-m"),
                                                QStringLiteral("GitEase: saved into the latest snapshot"), latest->branch,
                                                firstLine(result.standardOutput), latest->id}));
        });
    });
}

GitOperation *GitService::loadLeftOut(std::function<void(const QList<LeftOutMatch> &)> onResult)
{
    const QString description = L(QStringLiteral("operation.checkingLeftOut"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectToLeaveOut"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto paths = std::make_shared<QStringList>();
    // A folder left out whole is listed once, as "folder/", rather than file by file.
    const GitCommand list{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--others"), QStringLiteral("--ignored"),
                           QStringLiteral("--exclude-standard"), QStringLiteral("--directory")},
                          root};
    operation->addCommand(list, [paths, list](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(list, result);
            return;
        }
        *paths = zeroSeparated(result.standardOutput);
    });
    operation->addAction([root, paths, onResult](ScriptedGitOperation &self) {
        if (paths->isEmpty()) {
            onResult({});
            return;
        }
        GitCommand rules{{QStringLiteral("check-ignore"), QStringLiteral("-v"), QStringLiteral("-z"), QStringLiteral("--stdin")}, root};
        for (const QString &path : std::as_const(*paths)) {
            rules.standardInput += path.toUtf8();
            rules.standardInput += '\0';
        }
        // Exit code 1 means nothing matched, which is an answer rather than a failure.
        self.addCommand(rules, [rules, onResult](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.started || result.crashed || (result.exitCode != 0 && result.exitCode != 1)) {
                step.failWith(rules, result);
                return;
            }
            onResult(IgnoreList::parseCheckIgnore(result.standardOutput));
        });
    });
    return enqueue(operation);
}

GitOperation *GitService::stopLeavingOutPath(const QString &path, bool isFolder)
{
    const QString line = IgnoreList::exceptionFor(path, isFolder);
    QString shown = path;
    while (shown.endsWith(QLatin1Char('/')))
        shown.chop(1);
    return changeIgnoreList(ignoreFile(), [line](const QByteArray &before) { return IgnoreList::updated(before, {line}); },
                            L(QStringLiteral("snapshotMessage.broughtBackFromLeftOut"), {{QStringLiteral("file"), shown}}),
                            {isFolder ? shown + QLatin1Char('/') : shown}, QStringLiteral("guard_stillLeftOut"));
}

GitOperation *GitService::removeLeaveOutRule(const QString &listPath, int line, const QString &pattern)
{
    return changeIgnoreList(listPath, [line, pattern](const QByteArray &before) { return IgnoreList::withoutLine(before, line, pattern); },
                            L(QStringLiteral("snapshotMessage.noLongerLeftOut"), {{QStringLiteral("line"), pattern}}), {},
                            QStringLiteral("guard_leftOutListChanged"));
}

GitOperation *GitService::saveLeaveOutList(const QByteArray &contents)
{
    return changeIgnoreList(ignoreFile(), [contents](const QByteArray &) { return contents; },
                            L(QStringLiteral("snapshotMessage.leftOutListEdited")), {}, QStringLiteral("guard_leftOutListSame"));
}

GitOperation *GitService::changeIgnoreList(const QString &listPath, std::function<QByteArray(const QByteArray &)> change,
                                           const QString &message, const QStringList &mustShow, const QString &unchangedError)
{
    const QString description = L(QStringLiteral("operation.leavingOut"));
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectToLeaveOut"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (m_state->status().isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeLeavingOut"))));
    if (!IgnoreList::isProjectList(listPath))
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_leftOutElsewhere"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const bool hasSnapshot = m_state->status().hasFirstSnapshot();
    const QString indexPath = QDir(m_state->localFolder()).filePath(QStringLiteral("leave-out-index"));
    const QMap<QString, QString> separateIndex{{QStringLiteral("GIT_INDEX_FILE"), indexPath}};
    const QString filePath = PathUtils::absolutePath(root, listPath);
    auto before = std::make_shared<QByteArray>();

    addIdentityCheckSteps(*operation, root);

    operation->addAction([filePath, change, before, unchangedError](ScriptedGitOperation &self) {
        QFile file(filePath);
        if (file.exists()) {
            if (!file.open(QIODevice::ReadOnly)) {
                self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_leaveOutListNotSaved"), {}, file.errorString()));
                return;
            }
            *before = file.readAll();
            file.close();
        }
        const QByteArray after = change(*before);
        if (after == *before) {
            self.failWith(blocked(unchangedError));
            return;
        }
        QDir().mkpath(QFileInfo(filePath).path());
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(after) < 0)
            self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_leaveOutListNotSaved"), {}, file.errorString()));
    });

    if (!mustShow.isEmpty()) {
        // Git decides what is left out, so ask it: a later rule, or a folder's own list, can still win.
        GitCommand check{{QStringLiteral("check-ignore"), QStringLiteral("-q"), QStringLiteral("-z"), QStringLiteral("--stdin")}, root};
        for (const QString &path : mustShow) {
            check.standardInput += path.toUtf8();
            check.standardInput += '\0';
        }
        operation->addCommand(check, [check, filePath, before](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.started || result.crashed || (result.exitCode != 0 && result.exitCode != 1)) {
                self.failWith(check, result);
                return;
            }
            if (result.exitCode == 0) {
                QFile file(filePath);
                if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    file.write(*before);
                self.failWith(blocked(QStringLiteral("guard_stillLeftOut")));
            }
        });
    }

    operation->addAction([indexPath](ScriptedGitOperation &) {
        QDir().mkpath(QFileInfo(indexPath).path());
        QFile::remove(indexPath);
    });
    GitCommand readTree = writeCommand(root, hasSnapshot ? QStringList{QStringLiteral("read-tree"), QStringLiteral("HEAD")}
                                                         : QStringList{QStringLiteral("read-tree"), QStringLiteral("--empty")});
    readTree.extraEnvironment.insert(separateIndex);
    operation->addCommand(readTree);
    GitCommand addList = addOwnFilesCommand(root, {listPath});
    addList.extraEnvironment.insert(separateIndex);
    operation->addCommand(addList);

    auto hasChange = std::make_shared<bool>(!hasSnapshot);
    if (hasSnapshot) {
        GitCommand compare = writeCommand(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--quiet"),
                                                 QStringLiteral("HEAD")});
        compare.extraEnvironment.insert(separateIndex);
        operation->addCommand(compare, [hasChange](ScriptedGitOperation &, const GitResult &result) {
            *hasChange = result.started && !result.crashed && result.exitCode == 1;
        });
    }
    operation->addAction([this, root, listPath, message, separateIndex, hasChange, indexPath](ScriptedGitOperation &self) {
        if (*hasChange) {
            addSaveIntoLatestSteps(self, root, message, separateIndex);
            self.addCommand(addOwnFilesCommand(root, {listPath}));
        }
        self.addAction([indexPath](ScriptedGitOperation &) { QFile::remove(indexPath); });
    });

    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::saveTagLists(const std::optional<QList<SnapshotTag>> &conventions,
                                       const std::optional<QList<TagDefinition>> &tags)
{
    GitOperation *operation = saveProjectConfig(L(QStringLiteral("operation.savingTeamTags")), [conventions, tags](const QByteArray &before) {
        QByteArray after = before;
        if (conventions)
            after = ProjectConfig::withConventions(after, *conventions);
        if (tags)
            after = ProjectConfig::withTags(after, *tags);
        return after;
    }, L(QStringLiteral("snapshotMessage.teamTags")));
    if (conventions)
        SnapshotTags::setProjectConventions(m_state->root(), *conventions);
    return operation;
}

GitOperation *GitService::saveVersionColor(const QString &name, int index)
{
    return saveProjectConfig(L(QStringLiteral("operation.savingVersionColor")),
                             [name, index](const QByteArray &before) { return ProjectConfig::withVersionColor(before, name, index); },
                             L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), name}}));
}

GitOperation *GitService::saveProjectLook(const ProjectConfig::ProjectLook &look, const QByteArray &picturePng)
{
    QList<std::pair<QString, std::optional<QByteArray>>> files;
    if (look.icon != ProjectConfig::kPictureIcon)
        files.append({QString(ProjectConfig::kPicturePath), std::nullopt});
    else if (!picturePng.isEmpty())
        files.append({QString(ProjectConfig::kPicturePath), picturePng});
    return saveProjectConfig(L(QStringLiteral("operation.savingProjectLook")),
                             [look](const QByteArray &before) { return ProjectConfig::withLook(before, look); },
                             L(QStringLiteral("snapshotMessage.projectLook")), files);
}

GitOperation *GitService::saveMainFile(const std::optional<QString> &path)
{
    return saveProjectConfig(L(QStringLiteral("operation.savingMainFile")),
                             [path](const QByteArray &before) { return ProjectConfig::withMainFile(before, path); },
                             L(QStringLiteral("snapshotMessage.mainFile")));
}

GitOperation *GitService::saveAutoReserve(const ProjectConfig::AutoReserve &settings)
{
    return saveProjectConfig(L(QStringLiteral("operation.savingAutoReserve")),
                             [settings](const QByteArray &before) { return ProjectConfig::withAutoReserve(before, settings); },
                             L(QStringLiteral("snapshotMessage.autoReserve")));
}

GitOperation *GitService::saveOtherVersions(const ProjectConfig::OtherVersions &settings)
{
    m_otherVersionsKey.clear(); // look again with the new settings
    return saveProjectConfig(L(QStringLiteral("operation.savingOtherVersions")),
                             [settings](const QByteArray &before) { return ProjectConfig::withOtherVersions(before, settings); },
                             L(QStringLiteral("snapshotMessage.otherVersions")));
}

GitOperation *GitService::saveProjectConfig(const QString &description, std::function<QByteArray(const QByteArray &)> change,
                                            const QString &message,
                                            const QList<std::pair<QString, std::optional<QByteArray>>> &files)
{
    if (!m_state->isOpen())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_openProjectToLeaveOut"))));
    if (const std::optional<UserFacingError> stopped = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *stopped));
    if (m_state->status().isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnBeforeLeavingOut"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    operation->addAction([this, root, change, message, files](ScriptedGitOperation &self) {
        QFile file(SharedRecords::settingsFile(root, QStringLiteral("config.json")));
        const QByteArray before = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        SharedFiles changed{{QStringLiteral("config.json"), change(before)}};
        for (const auto &[extra, content] : files)
            changed.append({SharedRecords::sharedPathOf(extra), content});
        addWriteSharedSteps(self, root, changed, message);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
