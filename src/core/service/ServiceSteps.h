#pragma once

#include "core/errors/UserFacingError.h"
#include "core/model/FileChange.h"
#include "core/model/Snapshot.h"
#include "core/process/GitCommand.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// Building blocks shared by the GitService implementation files. Not part of the public API.
namespace gitease::core {

class ScriptedGitOperation;

namespace ServiceSteps {

QString firstLine(const QByteArray &output);

// A command that changes the repository.
GitCommand writeCommand(const QString &root, QStringList arguments);

// Paths passed on stdin, NUL-separated, taken literally (no wildcards) — safe for any name and count.
GitCommand pathspecCommand(const QString &root, QStringList arguments, const QStringList &paths);

// A single path argument taken literally.
GitCommand literalPathCommand(const QString &root, QStringList arguments, const QString &path);

// Stages files GitEase writes itself (`.gitease/`, `.gitignore`, `.gitattributes`), even when the
// project's own ignore list covers them (an Unreal `.gitignore` often ignores every name starting with a dot).
GitCommand addOwnFilesCommand(const QString &root, const QStringList &paths, bool includeRemoved = false);


bool anyConflicted(const QList<FileChange> &files);

// Fails the operation with IdentityMissing if no name or email is configured.
void addIdentityCheckSteps(ScriptedGitOperation &operation, const QString &root);

// Commits exactly `paths` with `message`. If there turns out to be nothing to save, fails with NotAllowed.
void addCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                    const QStringList &paths);

/// Reads who is saving and makes a new note file with one entry about `file` in `target` (no
/// target: a file note waiting for the next save) tagging `mentions`, then calls `written` with the
/// name it is known by (".gitease/notes/<userId>/<id>.json") and its contents. Nothing is written.
void addWriteNoteSteps(ScriptedGitOperation &operation, const QString &root, const std::optional<Snapshot> &target,
                       const QString &file, const QString &text, const QStringList &mentions,
                       std::function<void(ScriptedGitOperation &, const QString &path, const QByteArray &json)> written,
                       const QString &kind = {});

// Commits everything that is staged (used to finish bringing in another version). `environment`
// is added to the commit's, e.g. GIT_INDEX_FILE to save from a separate list of staged files.
void addCommitAllSteps(ScriptedGitOperation &operation, const QString &root, const QString &message,
                       const QMap<QString, QString> &environment = {});

// Repository-local GitEase settings (git config gitease.<key>).
void addSetConfigSteps(ScriptedGitOperation &operation, const QString &root, const QString &key, const QString &value);
void addUnsetConfigSteps(ScriptedGitOperation &operation, const QString &root, const QString &key);

} // namespace ServiceSteps
} // namespace gitease::core
