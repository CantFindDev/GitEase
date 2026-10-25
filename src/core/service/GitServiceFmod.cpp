#include "core/service/GitService.h"
// GitService: FMOD Studio projects (docs/16). Reads both sides of a project's Metadata folder, from
// snapshots or the project folder; the viewer compares them away from the interface's thread.

#include "core/fs/PathUtils.h"
#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/preview/FmodProject.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <memory>

namespace gitease::core {
namespace {

using Files = QHash<QString, QByteArray>;

/// How many copies of older FMOD projects are kept for Studio to open (docs/16).
constexpr int kFmodCopiesKept = 5;

/// Marks the copy in `copy` as just used and removes the ones used longest ago beyond kFmodCopiesKept.
void keepFewCopies(const QString &copy)
{
    QFile mark(copy + QStringLiteral("/.complete"));
    if (mark.open(QIODevice::ReadWrite))
        mark.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime);
    mark.close();
    QDir all(QFileInfo(copy).absolutePath());
    QHash<QString, QDateTime> lastUsed;
    for (const QString &name : all.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        lastUsed.insert(name, QFileInfo(all.filePath(name) + QStringLiteral("/.complete")).lastModified());
    for (const QString &name : FmodProjects::copiesToForget(lastUsed, kFmodCopiesKept, QFileInfo(copy).fileName()))
        QDir(all.filePath(name)).removeRecursively();
}

/// The object ids and paths `ls-tree -r -z` lists, blobs only.
QList<QPair<QString, QString>> blobsIn(const QByteArray &listing)
{
    QList<QPair<QString, QString>> blobs;
    for (const QByteArray &entry : listing.split('\0')) {
        const qsizetype tab = entry.indexOf('\t');
        if (tab < 0)
            continue;
        const QList<QByteArray> fields = entry.left(tab).split(' ');
        if (fields.size() == 3 && fields.at(1) == "blob")
            blobs.append({QString::fromLatin1(fields.at(2)), QString::fromUtf8(entry.mid(tab + 1))});
    }
    return blobs;
}

/// The contents `cat-file --batch` wrote for `blobs`, by path; false when the output is not that shape.
bool readBatch(const QByteArray &output, const QList<QPair<QString, QString>> &blobs, Files &files)
{
    qsizetype at = 0;
    for (const auto &blob : blobs) {
        const qsizetype end = output.indexOf('\n', at);
        if (end < 0)
            return false;
        const QList<QByteArray> header = output.mid(at, end - at).split(' ');
        if (header.size() != 3 || header.at(1) != "blob")
            return false;
        bool ok = false;
        const qsizetype size = header.at(2).toLongLong(&ok);
        if (!ok || end + 1 + size > output.size())
            return false;
        files.insert(blob.second, output.mid(end + 1, size));
        at = end + 1 + size + 1; // the contents end with a newline of the batch's own
    }
    return true;
}

/// Steps that read every file under `folder` as the snapshot `revision` has it into `files`. An
/// `optional` revision that does not exist reads as nothing.
void addReadSnapshotSteps(ScriptedGitOperation &operation, const QString &root, const QString &revision,
                          const QString &folder, std::shared_ptr<Files> files, bool optional = false)
{
    GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), revision, QStringLiteral("--"), folder}, root};
    list.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    operation.addCommand(list, [root, list, files, optional](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            if (!optional)
                self.failWith(list, result);
            return;
        }
        const auto blobs = blobsIn(result.standardOutput);
        if (blobs.isEmpty())
            return;
        GitCommand batch{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
        for (const auto &blob : blobs)
            batch.standardInput += blob.first.toLatin1() + '\n';
        self.addCommand(batch, [batch, blobs, files](ScriptedGitOperation &inner, const GitResult &read) {
            if (!read.succeeded() || !readBatch(read.standardOutput, blobs, *files))
                inner.failWith(batch, read);
        });
    });
}

/// Every file under `folder` in the project folder `root`, by repository-relative path.
Files readFolder(const QString &root, const QString &folder)
{
    Files files;
    const QString absolute = PathUtils::absolutePath(root, folder);
    QDirIterator it(absolute, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            files.insert(folder + QLatin1Char('/') + QDir(absolute).relativeFilePath(path), file.readAll());
    }
    return files;
}

} // namespace

GitOperation *GitService::loadFmodChanges(const QString &metadataFolder, const Snapshot &snapshot,
                                          std::function<void(const FmodFiles &)> onResult, const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString root = m_state->root();
    auto before = std::make_shared<Files>();
    auto now = std::make_shared<Files>();
    auto revisions = std::make_shared<QPair<QString, QString>>();

    if (snapshot.id.isEmpty()) {
        // The project folder against the latest snapshot, when there is one.
        const GitCommand head{{QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}, root};
        operation->addCommand(head, [root, metadataFolder, before, revisions](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded())
                return;
            revisions->first = QString::fromUtf8(result.standardOutput).trimmed();
            addReadSnapshotSteps(self, root, revisions->first, metadataFolder, before);
        });
        operation->addAction([root, metadataFolder, now](ScriptedGitOperation &) { *now = readFolder(root, metadataFolder); });
    } else {
        if (!snapshot.parents.isEmpty())
            addReadSnapshotSteps(*operation, root, snapshot.parents.first(), metadataFolder, before);
        addReadSnapshotSteps(*operation, root, snapshot.id, metadataFolder, now);
        *revisions = {snapshot.parents.value(0), snapshot.id};
    }
    operation->addAction([before, now, revisions, onResult = std::move(onResult)](ScriptedGitOperation &) {
        if (onResult)
            onResult(FmodFiles{*before, *now, revisions->first, revisions->second});
    });
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::loadPutAsideFmodChanges(const QString &metadataFolder, const PutAsideEntry &entry,
                                                  std::function<void(const FmodFiles &)> onResult, const QObject *requester)
{
    replacePendingDiff(requester, nullptr);
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString root = m_state->root();
    auto before = std::make_shared<Files>();
    auto now = std::make_shared<Files>();
    if (!entry.baseId.isEmpty())
        addReadSnapshotSteps(*operation, root, entry.baseId, metadataFolder, before);
    addReadSnapshotSteps(*operation, root, entry.id, metadataFolder, now);
    // Put-aside work keeps new files in a third parent of its own.
    if (entry.kind == PutAsideEntry::Kind::PutAside)
        addReadSnapshotSteps(*operation, root, entry.id + QStringLiteral("^3"), metadataFolder, now, true);
    operation->addAction([before, now, entry, onResult = std::move(onResult)](ScriptedGitOperation &) {
        if (onResult)
            onResult(FmodFiles{*before, *now, entry.baseId, entry.id});
    });
    replacePendingDiff(requester, operation);
    return enqueue(operation);
}

GitOperation *GitService::copyFmodProject(const QString &projectFolder, const QString &revision,
                                          std::function<void(const QString &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.preparingPreview")));
    const QString root = m_state->root();
    // One copy per snapshot, kept with this computer's own files; a finished copy is used again.
    const QString copy = QDir(m_state->localFolder()).filePath(QStringLiteral("fmod/") + revision);
    const QString target = projectFolder.isEmpty() ? copy : copy + QLatin1Char('/') + projectFolder.section(QLatin1Char('/'), -1);
    const QString done = copy + QStringLiteral("/.complete");
    const auto fsproIn = [target] {
        const QStringList found = QDir(target).entryList({QStringLiteral("*.fspro")}, QDir::Files);
        return found.isEmpty() ? QString() : QDir(target).filePath(found.first());
    };
    if (QFileInfo::exists(done)) {
        operation->addAction([copy, target, fsproIn, onResult](ScriptedGitOperation &) {
            // Studio keeps unsaved changes in .unsaved and brings them back on opening; a copy must
            // open as the snapshot has it, not with what someone tried in it last time.
            QDir(target + QStringLiteral("/.unsaved")).removeRecursively();
            keepFewCopies(copy);
            if (onResult)
                onResult(fsproIn());
        });
        return enqueue(operation);
    }
    GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), revision, QStringLiteral("--"),
                     projectFolder.isEmpty() ? QStringLiteral(".") : projectFolder}, root};
    list.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    operation->addCommand(list, [root, list, projectFolder, copy, target, done, fsproIn, onResult](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded()) {
            self.failWith(list, result);
            return;
        }
        const auto blobs = blobsIn(result.standardOutput);
        GitCommand batch{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
        for (const auto &blob : blobs)
            batch.standardInput += blob.first.toLatin1() + '\n';
        self.addCommand(batch, [root, batch, blobs, projectFolder, copy, target, done, fsproIn, onResult](ScriptedGitOperation &inner, const GitResult &read) {
            auto files = std::make_shared<Files>();
            if (!read.succeeded() || !readBatch(read.standardOutput, blobs, *files)) {
                inner.failWith(batch, read);
                return;
            }
            // A big file stored separately is only its pointer here: ask Git LFS for the file itself.
            for (auto it = files->cbegin(); it != files->cend(); ++it) {
                if (!it.value().startsWith("version https://git-lfs.github.com/spec/v1"))
                    continue;
                GitCommand smudge{{QStringLiteral("lfs"), QStringLiteral("smudge"), QStringLiteral("--"), it.key()}, root, it.value()};
                const QString path = it.key();
                inner.addCommand(smudge, [files, path](ScriptedGitOperation &, const GitResult &smudged) {
                    if (smudged.succeeded())
                        files->insert(path, smudged.standardOutput);
                });
            }
            inner.addAction([files, projectFolder, copy, target, done, fsproIn, onResult](ScriptedGitOperation &last) {
                QDir(copy).removeRecursively();
                for (auto it = files->cbegin(); it != files->cend(); ++it) {
                    const QString inside = projectFolder.isEmpty() ? it.key() : it.key().mid(projectFolder.size() + 1);
                    const QString path = target + QLatin1Char('/') + inside;
                    QDir().mkpath(QFileInfo(path).absolutePath());
                    QFile out(path);
                    if (!out.open(QIODevice::WriteOnly) || out.write(it.value()) != it.value().size()) {
                        last.failWith(problem(UserFacingError::Kind::FileInUse, QStringLiteral("err_otherVersionCopyNotWritten"), {}, out.errorString()));
                        return;
                    }
                }
                QFile mark(done);
                mark.open(QIODevice::WriteOnly);
                mark.close();
                keepFewCopies(copy);
                if (onResult)
                    onResult(fsproIn());
            });
        });
    });
    return enqueue(operation);
}

} // namespace gitease::core
