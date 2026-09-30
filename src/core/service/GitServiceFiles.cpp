#include "core/service/GitService.h"
// GitService: the whole project as the File tree shows it, on this computer or online.

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/fs/PreviewFiles.h"
#include "core/preview/FileKinds.h"
#include "core/service/ServiceSteps.h"
#include "core/i18n/Localization.h"
#include "core/parsing/LogParser.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/model/FileTreeModel.h"
#include "core/service/RepositoryState.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <memory>
#include <optional>

namespace gitease::core {
namespace {

/// The biggest past version written out for a thumbnail (docs/ui/06 §5).
constexpr qint64 kMaxVersionPictureBytes = 64 * 1024 * 1024;

/// The object id a Git LFS pointer file names, or nothing when `content` is not a pointer.
std::optional<QString> lfsPointerId(const QByteArray &content)
{
    if (content.size() > 1024 || !content.startsWith("version https://git-lfs"))
        return std::nullopt;
    for (const QByteArray &line : content.split('\n')) {
        if (line.startsWith("oid sha256:")) {
            const QString id = QString::fromLatin1(line.mid(11).trimmed());
            if (id.size() == 64)
                return id;
        }
    }
    return std::nullopt;
}

/// Reads `git ls-tree -r -z -l` output: "<mode> <type> <object> <size>\t<path>" per entry.
/// Submodules and anything else that is not a file are left out, and so are note files.
QList<ProjectFile> parseTreeListing(const QByteArray &output)
{
    QList<ProjectFile> files;
    for (const QByteArray &entry : output.split('\0')) {
        const qsizetype tab = entry.indexOf('\t');
        if (tab < 0)
            continue;
        const QList<QByteArray> fields = entry.left(tab).simplified().split(' ');
        if (fields.size() < 4 || fields.at(1) != "blob")
            continue;
        ProjectFile file;
        file.path = QString::fromUtf8(entry.mid(tab + 1));
        bool ok = false;
        file.size = fields.at(3).toLongLong(&ok);
        if (!ok)
            file.size = -1;
        if (!isNotePath(file.path))
            files.append(file);
    }
    return files;
}

/// Splits NUL-separated paths, leaving note files out.
QStringList splitPaths(const QByteArray &output)
{
    QStringList paths;
    for (const QByteArray &entry : output.split('\0')) {
        if (entry.isEmpty())
            continue;
        const QString path = QString::fromUtf8(entry);
        if (!isNotePath(path))
            paths.append(path);
    }
    return paths;
}

} // namespace

QString GitService::onlineRefForCurrentVersion() const
{
    const RepoStatus &status = m_state->status();
    if (!status.hasOnlineCopy() || !status.hasFirstSnapshot() || status.versionName.isEmpty())
        return {};
    return QStringLiteral("refs/remotes/origin/") + status.versionName;
}

GitOperation *GitService::loadProjectFiles(ProjectSide side, std::function<void(const ProjectFiles &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingProjectFiles")));
    const QString root = m_state->root();
    auto result = std::make_shared<ProjectFiles>();
    result->side = side;

    if (side == ProjectSide::Online) {
        const QString ref = onlineRefForCurrentVersion();
        if (ref.isEmpty()) {
            result->available = false;
            operation->addAction([result, onResult](ScriptedGitOperation &) { onResult(*result); });
            return enqueue(operation);
        }
        const GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("-l"),
                               QStringLiteral("--full-tree"), ref}, root};
        operation->addCommand(list, [result](ScriptedGitOperation &, const GitResult &listed) {
            if (listed.succeeded())
                result->files = parseTreeListing(listed.standardOutput);
            else
                result->available = false;
        });
        operation->addAction([result, onResult](ScriptedGitOperation &) { onResult(*result); });
        return enqueue(operation);
    }

    auto gone = std::make_shared<QSet<QString>>();
    for (const FileChange &change : m_state->status().files) {
        if (change.kind == ChangeKind::Deleted)
            gone->insert(change.path);
    }
    const GitCommand list{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--cached"), QStringLiteral("--others"),
                           QStringLiteral("--exclude-standard")}, root};
    operation->addCommand(list, [list, result, gone](ScriptedGitOperation &self, const GitResult &listed) {
        if (!listed.succeeded()) {
            self.failWith(list, listed);
            return;
        }
        QSet<QString> seen;
        for (const QString &path : splitPaths(listed.standardOutput)) {
            if (gone->contains(path) || seen.contains(path))
                continue;
            seen.insert(path);
            result->files.append({path, -1});
        }
    });
    operation->addAction([result, onResult](ScriptedGitOperation &) { onResult(*result); });
    return enqueue(operation);
}

GitOperation *GitService::loadOnlineDifferences(std::function<void(const QList<FileChange> &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.comparingWithOnline")));
    const QString ref = onlineRefForCurrentVersion();
    if (ref.isEmpty()) {
        operation->addAction([onResult](ScriptedGitOperation &) { onResult({}); });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    auto changes = std::make_shared<QList<FileChange>>();
    const GitCommand compare{{QStringLiteral("diff"), QStringLiteral("--name-status"), QStringLiteral("-z"), QStringLiteral("-M"),
                              QStringLiteral("--no-ext-diff"), ref, QStringLiteral("--")}, root};
    operation->addCommand(compare, [compare, changes](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(compare, result);
            return;
        }
        std::optional<QList<FileChange>> parsed = parseNameStatus(result.standardOutput);
        if (!parsed) {
            self.failWith(GitErrorTranslator::unexpectedOutput(compare, result));
            return;
        }
        *changes = std::move(*parsed);
    });
    const GitCommand untracked{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--others"),
                                QStringLiteral("--exclude-standard")}, root};
    operation->addCommand(untracked, [changes](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QString &path : splitPaths(result.standardOutput))
            changes->append({path, {}, ChangeKind::New, '?', '?'});
    });
    operation->addAction([changes, onResult](ScriptedGitOperation &) {
        changes->removeIf([](const FileChange &file) { return isNotePath(file.path); });
        onResult(*changes);
    });
    return enqueue(operation);
}

GitOperation *GitService::loadProjectFilePreview(const FileChange &file, ProjectSide side, bool compare,
                                                 std::function<void(const FileDiff &)> onResult,
                                                 const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString ref = onlineRefForCurrentVersion();
    DiffLoader::Revisions revisions;
    FileChange shown = file;
    const bool asFile = !compare || ref.isEmpty();
    if (asFile) {
        revisions.before.clear();
        revisions.after = side == ProjectSide::Online ? ref : QString();
        shown.kind = ChangeKind::New;
        shown.originalPath.clear();
    } else {
        revisions.before = ref;
        revisions.after.clear();
    }
    DiffLoader::addSteps(*operation, m_state->root(), shown, revisions, [asFile, onResult](const FileDiff &diff) {
        FileDiff result = diff;
        result.asFile = asFile;
        onResult(result);
    });
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::loadFileHistory(const QString &path, std::function<void(const QList<FileVersion> &)> onResult,
                                         int limit)
{
    auto *operation = newOperation(L(QStringLiteral("operation.readingFileHistory")));
    const QString maxCount = QStringLiteral("--max-count=%1").arg(limit);
    QStringList arguments{QStringLiteral("log"), QStringLiteral("--follow"), maxCount};
    arguments += logFormatArguments();
    arguments << QStringLiteral("--") << path;
    GitCommand log{arguments, m_state->root()};
    log.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    auto found = std::make_shared<QList<Snapshot>>();
    operation->addCommand(log, [found, log](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(log, result);
            return;
        }
        std::optional<QList<Snapshot>> snapshots = parseLog(result.standardOutput);
        if (!snapshots)
            self.failWith(GitErrorTranslator::unexpectedOutput(log, result));
        else
            *found = std::move(*snapshots);
    });

    QStringList followArguments = followPathArguments();
    followArguments << maxCount << QStringLiteral("--") << path;
    GitCommand follow{followArguments, m_state->root()};
    follow.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    auto names = std::make_shared<QHash<QString, QString>>();
    operation->addCommand(follow, [names, follow](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(follow, result);
            return;
        }
        std::optional<QHash<QString, QString>> parsed = parseFollowPaths(result.standardOutput);
        if (!parsed)
            self.failWith(GitErrorTranslator::unexpectedOutput(follow, result));
        else
            *names = std::move(*parsed);
    });
    operation->addAction([found, names, path, onResult](ScriptedGitOperation &) {
        QList<FileVersion> versions;
        versions.reserve(found->size());
        for (const Snapshot &snapshot : std::as_const(*found))
            versions.append({snapshot, names->value(snapshot.id, path)});
        onResult(versions);
    });
    return enqueue(operation);
}

GitOperation *GitService::extractFileVersion(const Snapshot &snapshot, const QString &pathInSnapshot,
                                            std::function<void(const QString &file)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString root = m_state->root();
    const QString object = snapshot.id + QLatin1Char(':') + pathInSnapshot;
    const QString suffix = QFileInfo(pathInSnapshot).suffix();
    auto written = std::make_shared<QString>();
    const GitCommand size{{QStringLiteral("cat-file"), QStringLiteral("-s"), object}, root};
    operation->addCommand(size, [root, object, suffix, written](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded() || QString::fromUtf8(result.standardOutput).trimmed().toLongLong() > kMaxVersionPictureBytes)
            return;
        const GitCommand content{{QStringLiteral("cat-file"), QStringLiteral("blob"), object}, root};
        self.addCommand(content, [root, suffix, written](ScriptedGitOperation &op, const GitResult &blob) {
            if (!blob.succeeded())
                return;
            const std::optional<QString> oid = lfsPointerId(blob.standardOutput);
            if (!oid) {
                *written = PreviewFiles::store(blob.standardOutput, suffix);
                return;
            }
            const GitCommand gitDir{{QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir")}, root};
            op.addCommand(gitDir, [root, suffix, written, id = *oid](ScriptedGitOperation &, const GitResult &dir) {
                if (!dir.succeeded())
                    return;
                const QString folder = QDir(root).absoluteFilePath(QString::fromUtf8(dir.standardOutput).trimmed());
                QFile local(QDir(folder).filePath(QStringLiteral("lfs/objects/%1/%2/%3").arg(id.left(2), id.mid(2, 2), id)));
                if (local.size() > kMaxVersionPictureBytes || !local.open(QIODevice::ReadOnly))
                    return;
                *written = PreviewFiles::store(local.readAll(), suffix);
            });
        });
    });
    operation->addAction([written, onResult](ScriptedGitOperation &) { onResult(*written); });
    return enqueue(operation);
}

GitOperation *GitService::loadFileVersionDiff(const Snapshot &snapshot, const FileChange &file,
                                             std::function<void(const FileDiff &)> onResult, const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const DiffLoader::Revisions revisions{snapshot.id, QString()};
    DiffLoader::addSteps(*operation, m_state->root(), file, revisions, std::move(onResult));
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::restoreFileAsCopy(const Snapshot &snapshot, const QString &path,
                                           std::function<void(const QString &copyPath)> onResult,
                                           const QString &pathInSnapshot)
{
    const QString description = L(QStringLiteral("operation.bringingBackCopy"));
    if (path.isEmpty() || snapshot.id.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noFileToRestore"))));
    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto copy = std::make_shared<QString>();
    const QString source = pathInSnapshot.isEmpty() ? path : pathInSnapshot;
    const GitCommand show{{QStringLiteral("cat-file"), QStringLiteral("--filters"), snapshot.id + QLatin1Char(':') + source}, root};
    operation->addCommand(show, [root, path, snapshot, copy, show](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(show, result);
            return;
        }
        *copy = copyNameFor(path, snapshot.when.date(), [&root](const QString &candidate) {
            return QFileInfo::exists(PathUtils::absolutePath(root, candidate));
        });
        const QString absolute = PathUtils::absolutePath(root, *copy);
        QDir().mkpath(QFileInfo(absolute).path());
        QFile out(absolute);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly) || out.write(result.standardOutput) != result.standardOutput.size())
            self.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
    });
    operation->addAction([copy, onResult, state = m_state](ScriptedGitOperation &) {
        state->changedFiles()->untickWhenListed(*copy);
        if (onResult)
            onResult(*copy);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
