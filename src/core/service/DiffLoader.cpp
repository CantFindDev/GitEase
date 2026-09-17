#include "core/service/DiffLoader.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/parsing/DiffParser.h"
#include "core/service/GitOperation.h"

#include <QFile>
#include <QFileInfo>

#include <memory>

namespace gitease::core::DiffLoader {
namespace {

using Callback = std::function<void(const FileDiff &)>;

int lineCount(const QList<DiffHunk> &hunks)
{
    int count = 0;
    for (const DiffHunk &hunk : hunks)
        count += int(hunk.lines.size());
    return count;
}

bool isLfsPointer(const QList<DiffHunk> &hunks)
{
    for (const DiffHunk &hunk : hunks) {
        for (const DiffLine &line : hunk.lines) {
            if (line.text.startsWith(QLatin1StringView("version https://git-lfs.github.com/spec/")))
                return true;
        }
    }
    return false;
}

// Reads at most `limit` bytes; the size on disk is reported separately.
QByteArray readHead(const QString &absolutePath, qint64 limit)
{
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(limit);
}

GitCommand readOnlyCommand(const QString &root, QStringList arguments)
{
    GitCommand cmd{std::move(arguments), root};
    cmd.extraEnvironment.insert(QStringLiteral("GIT_LITERAL_PATHSPECS"), QStringLiteral("1"));
    return cmd;
}

// New files (or any file in a project without snapshots): everything comes from disk.
void addNewFileSteps(ScriptedGitOperation &operation, const QString &root, FileDiff diff, Callback onResult)
{
    operation.addAction([root, diff, onResult](ScriptedGitOperation &) mutable {
        const QString absolute = PathUtils::absolutePath(root, diff.file.path);
        const QFileInfo info(absolute);
        if (!info.isFile()) {
            onResult(diff); // changed back or removed meanwhile: NoChanges
            return;
        }
        diff.afterSize = info.size();

        if (isPreviewableImagePath(diff.file.path)) {
            if (diff.afterSize > kMaxImageBytes) {
                diff.kind = FileDiff::Kind::TooLarge;
            } else {
                diff.kind = FileDiff::Kind::Image;
                diff.afterData = readHead(absolute, kMaxImageBytes);
            }
            onResult(diff);
            return;
        }

        const QByteArray content = readHead(absolute, kMaxTextBytes + 1);
        if (looksBinary(content)) {
            diff.kind = FileDiff::Kind::Binary;
        } else if (diff.afterSize > kMaxTextBytes) {
            diff.kind = FileDiff::Kind::TooLarge;
        } else {
            DiffHunk hunk = addedFileHunk(QString::fromUtf8(content));
            diff.kind = hunk.lines.size() > kMaxLines ? FileDiff::Kind::TooLarge : FileDiff::Kind::Text;
            if (diff.kind == FileDiff::Kind::Text && !hunk.lines.isEmpty())
                diff.hunks.append(std::move(hunk));
        }
        onResult(diff);
    });
}

void addImageSteps(ScriptedGitOperation &operation, const QString &root, FileDiff diff, Callback onResult)
{
    auto shared = std::make_shared<FileDiff>(std::move(diff));
    shared->kind = FileDiff::Kind::Image;
    const QString before = QStringLiteral("HEAD:") + (shared->file.originalPath.isEmpty() ? shared->file.path
                                                                                       : shared->file.originalPath);

    const GitCommand size = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("-s"), before});
    operation.addCommand(size, [shared, root, before](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            return; // not in the last snapshot after all: show only the new side
        shared->beforeSize = QString::fromUtf8(result.standardOutput).trimmed().toLongLong();
        if (shared->beforeSize > kMaxImageBytes) {
            shared->kind = FileDiff::Kind::TooLarge;
            return;
        }
        // --filters applies smudge filters, so Git LFS images come back as the real picture.
        const GitCommand content = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("--filters"), before});
        op.addCommand(content, [shared](ScriptedGitOperation &, const GitResult &contentResult) {
            if (contentResult.succeeded())
                shared->beforeData = contentResult.standardOutput;
        });
    });

    operation.addAction([shared, root, onResult](ScriptedGitOperation &) {
        if (shared->file.kind != ChangeKind::Deleted) {
            const QString absolute = PathUtils::absolutePath(root, shared->file.path);
            const QFileInfo info(absolute);
            if (info.isFile()) {
                shared->afterSize = info.size();
                if (shared->afterSize > kMaxImageBytes)
                    shared->kind = FileDiff::Kind::TooLarge;
                else if (shared->kind == FileDiff::Kind::Image)
                    shared->afterData = readHead(absolute, kMaxImageBytes);
            }
        }
        onResult(*shared);
    });
}

void addTextSteps(ScriptedGitOperation &operation, const QString &root, FileDiff diff, Callback onResult)
{
    QStringList args{QStringLiteral("diff"), QStringLiteral("HEAD"), QStringLiteral("--no-color"),
                     QStringLiteral("--no-ext-diff"), QStringLiteral("--no-textconv"), QStringLiteral("-M"),
                     QStringLiteral("--ignore-cr-at-eol"), QStringLiteral("--unified=3"), QStringLiteral("--"),
                     diff.file.path};
    if (!diff.file.originalPath.isEmpty())
        args << diff.file.originalPath;
    const GitCommand command = readOnlyCommand(root, args);

    operation.addCommand(command, [command, root, diff, onResult](ScriptedGitOperation &op,
                                                                  const GitResult &result) mutable {
        if (!result.succeeded()) {
            op.failWith(command, result);
            return;
        }
        if (result.standardOutput.size() > 2 * kMaxTextBytes) {
            diff.kind = FileDiff::Kind::TooLarge;
            onResult(diff);
            return;
        }
        std::optional<ParsedDiff> parsed = parseDiff(result.standardOutput);
        if (!parsed) {
            op.failWith(GitErrorTranslator::unexpectedOutput(command, result));
            return;
        }

        const QFileInfo onDisk(PathUtils::absolutePath(root, diff.file.path));
        if (diff.file.kind != ChangeKind::Deleted && onDisk.isFile())
            diff.afterSize = onDisk.size();

        if (parsed->binary || isLfsPointer(parsed->hunks)) {
            diff.kind = FileDiff::Kind::Binary;
        } else if (!parsed->hunks.isEmpty()) {
            diff.kind = lineCount(parsed->hunks) > kMaxLines ? FileDiff::Kind::TooLarge : FileDiff::Kind::Text;
            if (diff.kind == FileDiff::Kind::Text)
                diff.hunks = std::move(parsed->hunks);
        } else if (parsed->renamed) {
            diff.kind = FileDiff::Kind::RenameOnly;
        } else if (parsed->modeChanged) {
            diff.kind = FileDiff::Kind::PermissionsOnly;
        } else if (diff.file.kind == ChangeKind::Modified) {
            // Listed as changed, but identical once line endings are ignored.
            diff.kind = FileDiff::Kind::LineEndingsOnly;
        } else {
            diff.kind = FileDiff::Kind::NoChanges; // e.g. an empty file was deleted
        }
        onResult(diff);
    });
}

} // namespace

void addSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const FileChange &file,
              bool hasSnapshot, std::function<void(const FileDiff &)> onResult)
{
    FileDiff diff;
    diff.file = file;

    if (file.kind == ChangeKind::Conflicted) {
        diff.kind = FileDiff::Kind::Conflicted;
        operation.addAction([diff, onResult](ScriptedGitOperation &) { onResult(diff); });
        return;
    }
    if (file.kind == ChangeKind::New || !hasSnapshot) {
        addNewFileSteps(operation, repositoryRoot, std::move(diff), std::move(onResult));
        return;
    }
    if (isPreviewableImagePath(file.path)) {
        addImageSteps(operation, repositoryRoot, std::move(diff), std::move(onResult));
        return;
    }
    addTextSteps(operation, repositoryRoot, std::move(diff), std::move(onResult));
}

} // namespace gitease::core::DiffLoader
