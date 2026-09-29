#include "core/service/GitService.h"
// GitService: the whole project as the File tree shows it, on this computer or online.

#include "core/errors/GitErrorTranslator.h"
#include "core/i18n/Localization.h"
#include "core/parsing/LogParser.h"
#include "core/service/DiffLoader.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"

#include <QSet>

#include <memory>

namespace gitease::core {
namespace {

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
    const GitCommand deleted{{QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--deleted")}, root};
    operation->addCommand(deleted, [gone](ScriptedGitOperation &, const GitResult &listed) {
        if (listed.succeeded()) {
            for (const QString &path : splitPaths(listed.standardOutput))
                gone->insert(path);
        }
    });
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

} // namespace gitease::core
