#include "core/service/DiffLoader.h"
#include "core/preview/ShaderGraph.h"
#include "core/preview/UnityMaterial.h"
#include "core/i18n/Localization.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/PathUtils.h"
#include "core/fs/PreviewFiles.h"
#include "core/lfs/LfsPointer.h"
#include "core/preview/EmbeddedPreview.h"
#include "core/preview/FileKinds.h"
#include "core/parsing/DiffParser.h"
#include "core/service/GitOperation.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <memory>

namespace gitease::core::DiffLoader {
namespace {

using Callback = std::function<void(const FileDiff &)>;
using SharedDiff = std::shared_ptr<FileDiff>;

int lineCount(const QList<DiffHunk> &hunks)
{
    int count = 0;
    for (const DiffHunk &hunk : hunks)
        count += int(hunk.lines.size());
    return count;
}

// Whether the viewer draws the file from both its whole texts rather than from its changed lines:
// a Unity material on a ball, a Shader Graph as its graph.
bool keepsWholeText(const QString &path)
{
    return UnityMaterials::isMaterialPath(path) || ShaderGraphs::isShaderGraphPath(path);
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

enum class Side { Before, After };

// Fills one side's size (and content, if it is at most `maxBytes`) from a snapshot or from disk.
// Content from a snapshot goes through --filters, so Git LFS files come back as the real file.
void addSideSteps(ScriptedGitOperation &operation, const QString &root, const QString &revision,
                  const QString &path, Side side, qint64 maxBytes, SharedDiff diff)
{
    const auto store = [side, diff](qint64 size, QByteArray data) {
        (side == Side::Before ? diff->beforeSize : diff->afterSize) = size;
        (side == Side::Before ? diff->beforeData : diff->afterData) = std::move(data);
    };

    if (revision.isEmpty()) {
        operation.addAction([root, path, maxBytes, store](ScriptedGitOperation &) {
            const QString absolute = PathUtils::absolutePath(root, path);
            const QFileInfo info(absolute);
            if (info.isFile())
                store(info.size(), info.size() <= maxBytes ? readHead(absolute, maxBytes) : QByteArray());
        });
        return;
    }

    const QString object = revision + QLatin1Char(':') + path;
    const GitCommand size = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("-s"), object});
    operation.addCommand(size, [root, object, maxBytes, store](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            return; // the file doesn't exist on this side
        const qint64 bytes = QString::fromUtf8(result.standardOutput).trimmed().toLongLong();
        store(bytes, {});
        if (bytes > maxBytes)
            return;
        const GitCommand content = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("--filters"), object});
        op.addCommand(content, [bytes, store](ScriptedGitOperation &, const GitResult &contentResult) {
            if (contentResult.succeeded())
                store(bytes, contentResult.standardOutput);
        });
    });
}

// Fills one side of a video or a 3D model: its size, and a file the viewer can open. The project
// folder's own file is used as it is, so a model finds the textures beside it; a snapshot's version
// is copied out through --filters, so a Git LFS file arrives as the real thing.
void addMediaSideSteps(ScriptedGitOperation &operation, const QString &root, const QString &revision,
                       const QString &path, Side side, SharedDiff diff)
{
    const auto store = [side, diff](qint64 size, const QString &file) {
        (side == Side::Before ? diff->beforeSize : diff->afterSize) = size;
        (side == Side::Before ? diff->beforeFile : diff->afterFile) = file;
    };

    if (revision.isEmpty()) {
        operation.addAction([root, path, store](ScriptedGitOperation &) {
            const QString absolute = PathUtils::absolutePath(root, path);
            const QFileInfo info(absolute);
            if (info.isFile())
                store(info.size(), absolute);
        });
        return;
    }

    const QString object = revision + QLatin1Char(':') + path;
    const QString suffix = QFileInfo(path).suffix();
    const GitCommand size = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("-s"), object});
    operation.addCommand(size, [root, object, suffix, store](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            return; // the file doesn't exist on this side
        const qint64 bytes = QString::fromUtf8(result.standardOutput).trimmed().toLongLong();
        store(bytes, {});
        if (bytes > kMaxMediaBytes)
            return;
        const GitCommand content = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("--filters"), object});
        op.addCommand(content, [bytes, suffix, store](ScriptedGitOperation &, const GitResult &contentResult) {
            if (contentResult.succeeded())
                store(bytes, PreviewFiles::store(contentResult.standardOutput, suffix));
        });
    });
}

// A video or a 3D model: both sides as files the viewer opens itself.
void addMediaSteps(ScriptedGitOperation &operation, const QString &root, const QString &beforeRevision,
                   const QString &afterRevision, FileDiff::Kind kind, bool hasBefore, SharedDiff diff,
                   Callback onResult)
{
    const QString beforePath = diff->file.originalPath.isEmpty() ? diff->file.path : diff->file.originalPath;
    if (hasBefore)
        addMediaSideSteps(operation, root, beforeRevision, beforePath, Side::Before, diff);
    if (diff->file.kind != ChangeKind::Deleted)
        addMediaSideSteps(operation, root, afterRevision, diff->file.path, Side::After, diff);

    operation.addAction([kind, diff, onResult](ScriptedGitOperation &) {
        // A side that exists but has no file to open was too big to copy out, or could not be.
        const bool beforeMissing = diff->beforeSize >= 0 && diff->beforeFile.isEmpty();
        const bool afterMissing = diff->afterSize >= 0 && diff->afterFile.isEmpty();
        if (diff->beforeSize < 0 && diff->afterSize < 0)
            diff->kind = FileDiff::Kind::NoChanges;
        else if (beforeMissing || afterMissing)
            diff->kind = FileDiff::Kind::TooLarge;
        else
            diff->kind = kind;
        onResult(*diff);
    });
}

// Which viewer opens a file, for the kinds that are played or loaded from disk; Binary otherwise.
FileDiff::Kind mediaKind(const QString &path)
{
    if (isVideoPath(path))
        return FileDiff::Kind::Video;
    if (isModelPath(path))
        return FileDiff::Kind::Model;
    if (isAudioPath(path))
        return FileDiff::Kind::Audio;
    if (isMidiPath(path))
        return FileDiff::Kind::Midi;
    return FileDiff::Kind::Binary;
}

// A file that didn't exist before: show its whole content as added.
void addNewFileSteps(ScriptedGitOperation &operation, const QString &root, const Revisions &revisions,
                     SharedDiff diff, Callback onResult)
{
    const bool image = isPreviewableImagePath(diff->file.path);
    addSideSteps(operation, root, revisions.after, diff->file.path, Side::After,
                 image ? kMaxImageBytes : kMaxTextBytes, diff);

    operation.addAction([image, diff, onResult](ScriptedGitOperation &) {
        if (diff->afterSize < 0) {
            onResult(*diff); // changed back or removed meanwhile: NoChanges
            return;
        }
        if (image) {
            diff->kind = diff->afterSize > kMaxImageBytes ? FileDiff::Kind::TooLarge : FileDiff::Kind::Image;
        } else if (looksBinary(diff->afterData)) {
            diff->kind = FileDiff::Kind::Binary;
        } else if (diff->afterSize > kMaxTextBytes) {
            diff->kind = FileDiff::Kind::TooLarge;
        } else {
            DiffHunk hunk = addedFileHunk(QString::fromUtf8(diff->afterData));
            diff->kind = hunk.lines.size() > kMaxLines ? FileDiff::Kind::TooLarge : FileDiff::Kind::Text;
            if (diff->kind == FileDiff::Kind::Text && !hunk.lines.isEmpty())
                diff->hunks.append(std::move(hunk));
            else if (ShaderGraphs::isShaderGraphPath(diff->file.path))
                diff->kind = FileDiff::Kind::Text; // too many lines to list, but the graph is still drawn
        }
        // Pictures need their bytes to be shown at all, and a Markdown file needs its text so the
        // viewer can offer it rendered rather than as a diff (docs/07).
        if (diff->kind != FileDiff::Kind::Image && !isMarkdownPath(diff->file.path) && !keepsWholeText(diff->file.path))
            diff->afterData.clear();
        onResult(*diff);
    });
}

/// How much of an Unreal package is read for its thumbnail; the picture sits in the package header.
constexpr qint64 kUnrealHeadBytes = 16 * 1024 * 1024;

/// The thumbnail inside the start of an Unreal package, or nothing.
QByteArray unrealPicture(const QByteArray &head)
{
    QBuffer buffer;
    buffer.setData(head);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    return unrealThumbnail(buffer).value_or(QByteArray());
}

/// Fills one side of an Unreal package: its real size and the start of the file. A snapshot's big
/// file is read from the local big-file store only, so nothing is downloaded for a picture.
void addUnrealSideSteps(ScriptedGitOperation &operation, const QString &root, const QString &revision,
                        const QString &path, Side side, SharedDiff diff)
{
    const auto store = [side, diff](qint64 size, QByteArray head) {
        (side == Side::Before ? diff->beforeSize : diff->afterSize) = size;
        (side == Side::Before ? diff->beforeData : diff->afterData) = std::move(head);
    };
    if (revision.isEmpty()) {
        operation.addAction([root, path, store](ScriptedGitOperation &) {
            const QString absolute = PathUtils::absolutePath(root, path);
            const QFileInfo info(absolute);
            if (info.isFile())
                store(info.size(), readHead(absolute, kUnrealHeadBytes));
        });
        return;
    }
    const QString object = revision + QLatin1Char(':') + path;
    const GitCommand blob = readOnlyCommand(root, {QStringLiteral("cat-file"), QStringLiteral("blob"), object});
    operation.addCommand(blob, [root, store](ScriptedGitOperation &op, const GitResult &result) {
        if (!result.succeeded())
            return;
        const std::optional<QString> id = lfsPointerId(result.standardOutput);
        if (!id) {
            store(result.standardOutput.size(), result.standardOutput.left(kUnrealHeadBytes));
            return;
        }
        const GitCommand gitDir = readOnlyCommand(root, {QStringLiteral("rev-parse"), QStringLiteral("--git-common-dir")});
        op.addCommand(gitDir, [root, store, id = *id](ScriptedGitOperation &, const GitResult &dir) {
            if (!dir.succeeded())
                return;
            const QString folder = QDir(root).absoluteFilePath(QString::fromUtf8(dir.standardOutput).trimmed());
            const QString local = lfsObjectPath(folder, id);
            const QFileInfo info(local);
            if (info.isFile())
                store(info.size(), readHead(local, kUnrealHeadBytes));
        });
    });
}

/// An Unreal package shown as its saved thumbnail, so it opens in the picture viewer with every
/// comparison; a package with no thumbnail on either side stays a card.
void addUnrealSteps(ScriptedGitOperation &operation, const QString &root, const Revisions &revisions,
                    SharedDiff diff, Callback onResult)
{
    const bool hasBefore = diff->file.kind != ChangeKind::New && !revisions.before.isEmpty();
    if (hasBefore) {
        const QString beforePath = diff->file.originalPath.isEmpty() ? diff->file.path : diff->file.originalPath;
        addUnrealSideSteps(operation, root, revisions.before, beforePath, Side::Before, diff);
    }
    if (diff->file.kind != ChangeKind::Deleted)
        addUnrealSideSteps(operation, root, revisions.after, diff->file.path, Side::After, diff);
    operation.addAction([diff, onResult](ScriptedGitOperation &) {
        const QByteArray before = unrealPicture(diff->beforeData);
        const QByteArray after = unrealPicture(diff->afterData);
        diff->beforeData = before;
        diff->afterData = after;
        if (before.isEmpty() && after.isEmpty()) {
            diff->kind = diff->beforeSize < 0 && diff->afterSize < 0 ? FileDiff::Kind::NoChanges : FileDiff::Kind::Binary;
            diff->beforeData.clear();
            diff->afterData.clear();
        } else {
            diff->kind = FileDiff::Kind::Image;
        }
        onResult(*diff);
    });
}

void addImageSteps(ScriptedGitOperation &operation, const QString &root, const Revisions &revisions,
                   SharedDiff diff, Callback onResult)
{
    const QString beforePath = diff->file.originalPath.isEmpty() ? diff->file.path : diff->file.originalPath;
    addSideSteps(operation, root, revisions.before, beforePath, Side::Before, kMaxImageBytes, diff);
    if (diff->file.kind != ChangeKind::Deleted)
        addSideSteps(operation, root, revisions.after, diff->file.path, Side::After, kMaxImageBytes, diff);

    operation.addAction([diff, onResult](ScriptedGitOperation &) {
        const bool tooLarge = diff->beforeSize > kMaxImageBytes || diff->afterSize > kMaxImageBytes;
        diff->kind = tooLarge ? FileDiff::Kind::TooLarge : FileDiff::Kind::Image;
        onResult(*diff);
    });
}

void addTextSteps(ScriptedGitOperation &operation, const QString &root, const Revisions &revisions,
                  SharedDiff diff, Callback onResult)
{
    QStringList args{QStringLiteral("diff"), revisions.before};
    if (!revisions.after.isEmpty())
        args << revisions.after;
    args << QStringLiteral("--no-color") << QStringLiteral("--no-ext-diff") << QStringLiteral("--no-textconv")
         << QStringLiteral("-M") << QStringLiteral("--ignore-cr-at-eol") << QStringLiteral("--unified=3")
         << QStringLiteral("--") << diff->file.path;
    if (!diff->file.originalPath.isEmpty())
        args << diff->file.originalPath;
    const GitCommand command = readOnlyCommand(root, args);

    operation.addCommand(command, [command, root, revisions, diff, onResult](ScriptedGitOperation &op,
                                                                             const GitResult &result) {
        if (!result.succeeded()) {
            op.failWith(command, result);
            return;
        }
        if (result.standardOutput.size() > 2 * kMaxTextBytes) {
            diff->kind = FileDiff::Kind::TooLarge;
            onResult(*diff);
            return;
        }
        std::optional<ParsedDiff> parsed = parseDiff(result.standardOutput);
        if (!parsed) {
            op.failWith(GitErrorTranslator::unexpectedOutput(command, result));
            return;
        }

        if (revisions.after.isEmpty() && diff->file.kind != ChangeKind::Deleted) {
            const QFileInfo onDisk(PathUtils::absolutePath(root, diff->file.path));
            if (onDisk.isFile())
                diff->afterSize = onDisk.size();
        }

        if (parsed->binary || isLfsPointer(parsed->hunks)) {
            diff->kind = FileDiff::Kind::Binary;
            // Sizes are all a binary preview can show, so both sides are worth a round trip:
            // "4.0 kB -> 4.9 kB" says something; "4.9 kB" on its own does not.
            const QString beforePath = diff->file.originalPath.isEmpty() ? diff->file.path
                                                                        : diff->file.originalPath;
            if (diff->beforeSize < 0 && diff->file.kind != ChangeKind::New && !revisions.before.isEmpty())
                addSideSteps(op, root, revisions.before, beforePath, Side::Before, 0, diff);
            if (diff->afterSize < 0 && diff->file.kind != ChangeKind::Deleted)
                addSideSteps(op, root, revisions.after, diff->file.path, Side::After, 0, diff);
            op.addAction([diff, onResult](ScriptedGitOperation &) { onResult(*diff); });
            return;
        } else if (!parsed->hunks.isEmpty()) {
            diff->kind = lineCount(parsed->hunks) > kMaxLines ? FileDiff::Kind::TooLarge : FileDiff::Kind::Text;
            if (diff->kind == FileDiff::Kind::Text)
                diff->hunks = std::move(parsed->hunks);
            else if (ShaderGraphs::isShaderGraphPath(diff->file.path))
                diff->kind = FileDiff::Kind::Text; // too many lines to list, but the graph is still drawn
            if (diff->kind == FileDiff::Kind::Text && keepsWholeText(diff->file.path)) {
                // Both whole texts, so the viewer can show the material on a ball, or the graph,
                // before and now.
                const QString beforePath = diff->file.originalPath.isEmpty() ? diff->file.path : diff->file.originalPath;
                if (diff->file.kind != ChangeKind::New)
                    addSideSteps(op, root, revisions.before, beforePath, Side::Before, kMaxTextBytes, diff);
                if (diff->file.kind != ChangeKind::Deleted)
                    addSideSteps(op, root, revisions.after, diff->file.path, Side::After, kMaxTextBytes, diff);
                op.addAction([diff, onResult](ScriptedGitOperation &) { onResult(*diff); });
                return;
            }
            if (diff->kind == FileDiff::Kind::Text && isMarkdownPath(diff->file.path)
                && diff->file.kind != ChangeKind::Deleted) {
                // The whole new text, so the viewer can render the page instead of the changes.
                addSideSteps(op, root, revisions.after, diff->file.path, Side::After, kMaxTextBytes, diff);
                op.addAction([diff, onResult](ScriptedGitOperation &) { onResult(*diff); });
                return;
            }
        } else if (parsed->renamed) {
            diff->kind = FileDiff::Kind::RenameOnly;
        } else if (parsed->modeChanged) {
            diff->kind = FileDiff::Kind::PermissionsOnly;
        } else if (diff->file.kind == ChangeKind::Modified) {
            // Listed as changed, but identical once line endings are ignored.
            diff->kind = FileDiff::Kind::LineEndingsOnly;
        } else {
            diff->kind = FileDiff::Kind::NoChanges; // e.g. an empty file was deleted
        }
        onResult(*diff);
    });
}

// A file both sides changed: compare "yours" (index stage 2) with "theirs" (stage 3).
void addConflictSteps(ScriptedGitOperation &operation, const QString &root, bool yoursIsStage3, SharedDiff diff,
                      Callback onResult)
{
    const QString yours = yoursIsStage3 ? QStringLiteral(":3") : QStringLiteral(":2");
    const QString theirs = yoursIsStage3 ? QStringLiteral(":2") : QStringLiteral(":3");
    const QString path = diff->file.path;
    const FileDiff::Kind media = mediaKind(path);
    if (media != FileDiff::Kind::Binary) {
        diff->beforeLabel = L(QStringLiteral("conflict.yours"));
        diff->afterLabel = L(QStringLiteral("conflict.theirs"));
        addMediaSteps(operation, root, yours, theirs, media, true, diff, std::move(onResult));
        return;
    }
    const bool image = isPreviewableImagePath(path);
    const qint64 maxBytes = image ? kMaxImageBytes : kMaxTextBytes;
    diff->beforeLabel = L(QStringLiteral("conflict.yours"));
    diff->afterLabel = L(QStringLiteral("conflict.theirs"));
    addSideSteps(operation, root, yours, path, Side::Before, maxBytes, diff);
    addSideSteps(operation, root, theirs, path, Side::After, maxBytes, diff);

    operation.addAction([root, path, image, maxBytes, diff, onResult, yours, theirs](ScriptedGitOperation &op) {
        const bool tooLarge = diff->beforeSize > maxBytes || diff->afterSize > maxBytes;
        if (tooLarge || image) {
            diff->kind = tooLarge ? FileDiff::Kind::TooLarge : FileDiff::Kind::Image;
            onResult(*diff);
            return;
        }
        if (looksBinary(diff->beforeData) || looksBinary(diff->afterData)) {
            diff->kind = FileDiff::Kind::Binary;
            onResult(*diff);
            return;
        }
        diff->kind = FileDiff::Kind::Text;
        if (diff->beforeSize < 0 || diff->afterSize < 0) {
            // One side deleted the file: show the remaining side as added or removed lines.
            const bool onlyTheirs = diff->beforeSize < 0;
            DiffHunk hunk = addedFileHunk(QString::fromUtf8(onlyTheirs ? diff->afterData : diff->beforeData));
            if (!onlyTheirs) {
                for (DiffLine &line : hunk.lines) {
                    line.type = DiffLine::Type::Removed;
                    std::swap(line.oldNumber, line.newNumber);
                }
            }
            if (!hunk.lines.isEmpty())
                diff->hunks.append(hunk);
            diff->beforeData.clear();
            diff->afterData.clear();
            onResult(*diff);
            return;
        }
        const GitCommand compare = readOnlyCommand(root, {QStringLiteral("diff"), QStringLiteral("--no-color"),
                                                          QStringLiteral("--no-ext-diff"), QStringLiteral("--ignore-cr-at-eol"),
                                                          QStringLiteral("--unified=3"), yours + QLatin1Char(':') + path,
                                                          theirs + QLatin1Char(':') + path});
        op.addCommand(compare, [diff, onResult](ScriptedGitOperation &, const GitResult &result) {
            diff->beforeData.clear();
            diff->afterData.clear();
            const std::optional<ParsedDiff> parsed = result.started ? parseDiff(result.standardOutput) : std::nullopt;
            if (!parsed)
                diff->kind = FileDiff::Kind::Conflicted; // explain in words instead
            else if (parsed->hunks.isEmpty())
                diff->kind = FileDiff::Kind::LineEndingsOnly;
            else
                diff->hunks = parsed->hunks;
            onResult(*diff);
        });
    });
}

/// Reads Git's id for the content on the side shown (Advanced mode's Id row); nothing when it has none.
void addObjectIdSteps(ScriptedGitOperation &operation, const QString &root, const Revisions &revisions, SharedDiff diff)
{
    const bool folder = revisions.after.isEmpty();
    const QString revision = folder ? revisions.before : revisions.after;
    if (revision.isEmpty() || diff->file.kind == ChangeKind::Deleted)
        return;
    const QString path = folder && !diff->file.originalPath.isEmpty() ? diff->file.originalPath : diff->file.path;
    const GitCommand id = readOnlyCommand(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("--quiet"),
                                                 revision + QLatin1Char(':') + path});
    operation.addCommand(id, [diff, folder](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded())
            return; // new on this side
        diff->objectId = QString::fromUtf8(result.standardOutput).trimmed();
        diff->objectIdIsLastSaved = folder;
    });
}

} // namespace

void addSteps(ScriptedGitOperation &operation, const QString &repositoryRoot, const FileChange &file,
              const Revisions &revisions, std::function<void(const FileDiff &)> onResult)
{
    auto diff = std::make_shared<FileDiff>();
    diff->file = file;

    if (file.kind == ChangeKind::Conflicted) {
        addConflictSteps(operation, repositoryRoot, revisions.yoursIsStage3, diff, std::move(onResult));
        return;
    }
    addObjectIdSteps(operation, repositoryRoot, revisions, diff);
    const FileDiff::Kind media = mediaKind(file.path);
    if (media != FileDiff::Kind::Binary) {
        const bool hasBefore = file.kind != ChangeKind::New && !revisions.before.isEmpty();
        addMediaSteps(operation, repositoryRoot, revisions.before, revisions.after, media, hasBefore, diff,
                      std::move(onResult));
        return;
    }
    if (isUnrealAsset(file.path)) {
        addUnrealSteps(operation, repositoryRoot, revisions, diff, std::move(onResult));
        return;
    }
    if (file.kind == ChangeKind::New || revisions.before.isEmpty()) {
        addNewFileSteps(operation, repositoryRoot, revisions, diff, std::move(onResult));
        return;
    }
    if (isPreviewableImagePath(file.path)) {
        addImageSteps(operation, repositoryRoot, revisions, diff, std::move(onResult));
        return;
    }
    addTextSteps(operation, repositoryRoot, revisions, diff, std::move(onResult));
}

} // namespace gitease::core::DiffLoader
