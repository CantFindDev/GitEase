// GitService: looking inside a file both sides changed, and saving the file the user combined.

#include "core/service/GitService.h"

#include "core/fs/PathUtils.h"
#include "core/merge/MergeDocument.h"
#include "core/parsing/DiffParser.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

} // namespace

GitOperation *GitService::loadConflict(const QString &path, std::function<void(const ConflictFile &)> onResult)
{
    auto *operation = newOperation(tr("Opening both versions"));
    const QString root = m_state->root();
    // While syncing, git's "ours" (stage 2) is the online side; see resolveConflict().
    const bool yoursIsStage3 = m_state->status().replaying;
    auto file = std::make_shared<ConflictFile>();
    file->path = path;

    const auto readStage = [root, path](ScriptedGitOperation &op, int stage, QByteArray *content, bool *missing) {
        const GitCommand blob{{QStringLiteral("cat-file"), QStringLiteral("blob"), QStringLiteral(":%1:").arg(stage) + path}, root};
        op.addCommand(blob, [content, missing](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                *content = result.standardOutput;
            else if (missing)
                *missing = true;
        });
    };
    readStage(*operation, 1, &file->base, nullptr);
    readStage(*operation, yoursIsStage3 ? 3 : 2, &file->yours, &file->yoursDeleted);
    readStage(*operation, yoursIsStage3 ? 2 : 3, &file->theirs, &file->theirsDeleted);

    auto tempDir = std::make_shared<QTemporaryDir>();
    operation->addAction([root, file, tempDir, onResult](ScriptedGitOperation &self) {
        file->binary = looksBinary(file->yours) || looksBinary(file->theirs) || looksBinary(file->base);
        if (file->binary || file->yoursDeleted || file->theirsDeleted) {
            onResult(*file); // nothing to combine line by line
            return;
        }
        QStringList paths;
        const QList<QByteArray> contents{file->yours, file->base, file->theirs};
        for (int i = 0; i < 3; ++i) {
            paths.append(tempDir->filePath(QStringLiteral("side%1").arg(i)));
            QFile out(paths.last());
            if (!tempDir->isValid() || !out.open(QIODevice::WriteOnly) || out.write(contents[i]) < 0) {
                self.failWith(notAllowed(text("Couldn't open both versions"), text("GitEase couldn't write a temporary file.")));
                return;
            }
        }
        const GitCommand merge{{QStringLiteral("merge-file"), QStringLiteral("-p"), QStringLiteral("--diff3"),
                                QStringLiteral("--marker-size=%1").arg(MergeDocument::kMarkerSize),
                                QStringLiteral("-L"), QStringLiteral("yours"), QStringLiteral("-L"), QStringLiteral("base"),
                                QStringLiteral("-L"), QStringLiteral("theirs"), paths[0], paths[1], paths[2]},
                               root};
        self.addCommand(merge, [file, tempDir, merge, onResult](ScriptedGitOperation &step, const GitResult &result) {
            // The exit code is the number of conflicts; above 127 means merge-file itself failed.
            if (!result.started || result.crashed || result.exitCode > 127) {
                step.failWith(merge, result);
                return;
            }
            file->diff3 = result.standardOutput;
            onResult(*file);
        });
    });
    return enqueue(operation);
}

GitOperation *GitService::resolveConflictWithContent(const QString &path, const QByteArray &content)
{
    auto *operation = newOperation(tr("Saving the combined file"));
    const QString root = m_state->root();
    const QString absolute = PathUtils::absolutePath(root, path);
    operation->addAction([absolute, content](ScriptedGitOperation &self) {
        QDir().mkpath(QFileInfo(absolute).absolutePath());
        QFile out(absolute);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(content) != content.size()) {
            self.failWith(UserFacingError{UserFacingError::Kind::FileInUse, text("A file is in use"),
                                          text("The combined file couldn't be written."),
                                          text("Close the program using this file and try again."), out.errorString()});
        }
    });
    operation->addCommand(literalPathCommand(root, {QStringLiteral("add")}, path));
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
