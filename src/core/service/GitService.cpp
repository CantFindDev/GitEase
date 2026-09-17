#include "core/service/GitService.h"

#include "core/errors/GitErrorTranslator.h"
#include "core/fs/FileSystemProbe.h"
#include "core/parsing/StatusParser.h"
#include "core/service/GitOperation.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace gitease::core {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("GitService", text);
}

QStringList outputLines(const QByteArray &output)
{
    QStringList lines = QString::fromUtf8(output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    return lines;
}

FolderInspection interpretRevParse(const QString &folder, const GitResult &result)
{
    using Kind = FolderInspection::Kind;
    if (!result.succeeded()) {
        if (result.standardError.contains(QLatin1StringView("not a git repository"), Qt::CaseInsensitive))
            return {Kind::NotRepository, folder, {}};
        return {Kind::Unsupported, folder, {}}; // e.g. inside .git: "must be run in a work tree"
    }
    const QStringList lines = outputLines(result.standardOutput);
    if (!lines.isEmpty() && lines.first() == QLatin1StringView("true"))
        return {Kind::Unsupported, folder, {}};
    if (lines.size() < 2)
        return {Kind::Missing, folder, {}}; // signals unexpected output to the caller

    const QString root = QDir::cleanPath(lines.at(1));
    const Kind kind = QFileInfo(root) == QFileInfo(folder) ? Kind::RepositoryRoot : Kind::InsideRepository;
    return {kind, folder, root};
}

} // namespace

GitService::GitService(GitExecutable executable, QObject *parent)
    : IGitBackend(parent)
    , m_executable(std::move(executable))
    , m_state(new RepositoryState(this))
    , m_queue(new OperationQueue(this))
{
}

ScriptedGitOperation *GitService::newOperation(const QString &description)
{
    return new ScriptedGitOperation(description, m_executable);
}

GitOperation *GitService::inspectFolder(const QString &folder,
                                        std::function<void(const FolderInspection &)> onResult)
{
    auto *operation = newOperation(tr("Checking the folder"));
    const QString absolute = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());

    if (!QFileInfo(absolute).isDir()) {
        operation->addAction([absolute, onResult](ScriptedGitOperation &) {
            onResult({FolderInspection::Kind::Missing, absolute, {}});
        });
    } else {
        GitCommand command{{QStringLiteral("rev-parse"), QStringLiteral("--is-bare-repository"),
                            QStringLiteral("--show-toplevel")},
                           absolute};
        operation->addCommand(command, [command, absolute, onResult](ScriptedGitOperation &self,
                                                                     const GitResult &result) {
            // Failures that aren't about the folder itself (git missing, untrusted folder) are errors.
            const bool folderAnswer = result.succeeded()
                || result.standardError.contains(QLatin1StringView("not a git repository"), Qt::CaseInsensitive)
                || result.standardError.contains(QLatin1StringView("must be run in a work tree"), Qt::CaseInsensitive);
            if (!folderAnswer) {
                self.failWith(command, result);
                return;
            }
            const FolderInspection inspection = interpretRevParse(absolute, result);
            if (result.succeeded() && inspection.kind == FolderInspection::Kind::Missing) {
                self.failWith(GitErrorTranslator::unexpectedOutput(command, result));
                return;
            }
            onResult(inspection);
        });
    }
    m_queue->enqueue(operation);
    return operation;
}

GitOperation *GitService::createRepository(const QString &folder)
{
    auto *operation = newOperation(tr("Starting to track the folder"));
    GitCommand command{{QStringLiteral("init")}, folder};
    command.readOnly = false;
    operation->addCommand(command);
    m_queue->enqueue(operation);
    return operation;
}

GitOperation *GitService::openRepository(const QString &root)
{
    const QString cleanRoot = QDir::cleanPath(root);
    auto *operation = newOperation(tr("Opening the project"));
    operation->addAction([this, cleanRoot](ScriptedGitOperation &) {
        m_state->open(cleanRoot, FileSystemProbe::isCaseSensitive(cleanRoot));
    });
    addStatusSteps(*operation);
    m_queue->enqueue(operation);
    return operation;
}

void GitService::closeRepository()
{
    m_queue->cancelAll();
    m_state->close();
}

GitOperation *GitService::refreshStatus()
{
    if (m_pendingRefresh && m_pendingRefresh->state() == GitOperation::State::Pending)
        return m_pendingRefresh;

    auto *operation = newOperation(tr("Looking for changes"));
    addStatusSteps(*operation);
    m_pendingRefresh = operation;
    m_queue->enqueue(operation);
    return operation;
}

void GitService::addStatusSteps(ScriptedGitOperation &operation)
{
    // The command is built when the step runs, so it always targets the repository open at that time.
    operation.addAction([this](ScriptedGitOperation &self) {
        if (!m_state->isOpen()) {
            self.finishEarly();
            return;
        }
        const QString root = m_state->root();
        GitCommand command{{QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("-z"),
                            QStringLiteral("--branch"), QStringLiteral("--untracked-files=all")},
                           root};
        self.addCommand(command, [this, command, root](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded()) {
                step.failWith(command, result);
                return;
            }
            std::optional<RepoStatus> status = parseStatus(result.standardOutput);
            if (!status) {
                step.failWith(GitErrorTranslator::unexpectedOutput(command, result));
                return;
            }
            if (m_state->root() == root) // ignore results for a project that was closed meanwhile
                m_state->setStatus(std::move(*status));
        });
    });
}

} // namespace gitease::core
