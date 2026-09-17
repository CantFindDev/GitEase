// GitService: storing big files separately (Git LFS) and the reservations that keep two people
// from painting over each other's work.

#include "core/service/GitService.h"

#include "core/errors/ErrorCatalog.h"
#include "core/fs/PathUtils.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/parsing/LockParser.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QFile>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

QString attributesFile()
{
    return QStringLiteral(".gitattributes");
}

// The shared list of big file types as it is on disk right now. Missing file = nothing is stored
// separately, which is the normal state of a new project.
QByteArray readAttributes(const QString &root)
{
    QFile file(PathUtils::absolutePath(root, attributesFile()));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

UserFacingError lfsMissing()
{
    const ErrorEntry *entry = ErrorCatalog::find(QStringLiteral("GE-422"));
    Q_ASSERT(entry);
    return ErrorCatalog::toError(*entry);
}

} // namespace

// ---- Which kinds of file are stored separately ----

GitOperation *GitService::loadLargeFileSetup(std::function<void(const LargeFileSetup &)> onResult)
{
    const QString description = tr("Checking how big files are stored");
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Open a project first"),
                                                                tr("Big files are set up for one project at a time."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    auto setup = std::make_shared<LargeFileSetup>();

    // Not installed is an answer, not a failure: the window says so instead of showing an error.
    const GitCommand version{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
    operation->addCommand(version, [setup](ScriptedGitOperation &, const GitResult &result) {
        setup->available = result.succeeded();
    });
    operation->addAction([root, setup, onResult](ScriptedGitOperation &) {
        setup->trackedPatterns = LargeFileTypes::trackedPatterns(readAttributes(root));
        onResult(*setup);
    });
    return enqueue(operation);
}

GitOperation *GitService::setLargeFileTypes(const QStringList &patterns, const QStringList &stopTracking)
{
    const QString description = tr("Setting up big file storage");
    if (!m_state->isOpen()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Open a project first"),
                                                                tr("Big files are set up for one project at a time."))));
    }
    if (const std::optional<UserFacingError> blocked = blockedWhileDeciding())
        return enqueue(blockedOperation(description, *blocked));
    if (m_state->status().isVisiting()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Return to latest first"),
            tr("You're looking at an old snapshot, and this change has to be saved as a new snapshot."),
            tr("Choose \"Return to latest\", then set up big files again."))));
    }
    if (patterns.isEmpty() && stopTracking.isEmpty()) {
        return enqueue(blockedOperation(description, notAllowed(tr("Nothing chosen"),
            tr("Tick the kinds of file that are usually big in this project."))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();

    // 1. Without Git LFS the files would quietly be stored whole, so stop before anything changes.
    const GitCommand version{{QStringLiteral("lfs"), QStringLiteral("version")}, root};
    operation->addCommand(version, [](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(lfsMissing());
    });

    // 2. Whose snapshot this will be.
    addIdentityCheckSteps(*operation, root);

    // 3. Teach this copy of the project to hand those files to Git LFS (only touches .git/config).
    operation->addCommand(writeCommand(root, {QStringLiteral("lfs"), QStringLiteral("install"),
                                              QStringLiteral("--local")}));

    // 4. Write the list everyone shares. Lines GitEase didn't write are kept as they are.
    operation->addAction([root, patterns, stopTracking](ScriptedGitOperation &self) {
        const QByteArray before = readAttributes(root);
        const QByteArray after = LargeFileTypes::updated(before, patterns, stopTracking);
        if (after == before)
            return; // already set up this way; step 5 notices there is nothing to save

        QFile file(PathUtils::absolutePath(root, attributesFile()));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(after) < 0) {
            self.failWith(UserFacingError{UserFacingError::Kind::Unknown,
                                          tr("The list of big file types couldn't be saved"),
                                          tr("GitEase couldn't write the file that remembers which files are big."),
                                          tr("Check that the project folder isn't read-only, then try again."),
                                          file.errorString()});
            return;
        }
        file.close();
    });

    // 5. Save it as its own snapshot, so everyone gets the same setup with the next sync.
    operation->addCommand(literalPathCommand(root, {QStringLiteral("add")}, attributesFile()));
    const GitCommand staged = writeCommand(root, {QStringLiteral("diff"), QStringLiteral("--cached"),
                                                  QStringLiteral("--quiet"), QStringLiteral("--"),
                                                  attributesFile()});
    // `diff --cached --quiet` leaves with 1 when there is something to save, 0 when there isn't.
    auto hasChange = std::make_shared<bool>(false);
    operation->addCommand(staged, [hasChange](ScriptedGitOperation &, const GitResult &result) {
        *hasChange = result.started && !result.crashed && result.exitCode == 1;
    });

    operation->addAction([root, hasChange](ScriptedGitOperation &self) {
        if (!*hasChange)
            return; // already set up this way; nothing is saved and nothing is lost
        const QString summary = LargeFileTypes::summarize(LargeFileTypes::trackedPatterns(readAttributes(root)));
        const QString message = summary.isEmpty()
            ? tr("Set up how big files are stored")
            : tr("Store big files separately: %1").arg(summary);
        addCommitSteps(self, root, message, {attributesFile()});
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

// ---- Reserving a file ----

void GitService::addLockSteps(ScriptedGitOperation &operation, const QString &root)
{
    operation.addAction([this, root](ScriptedGitOperation &self) {
        if (m_state->root() != root)
            return; // a different project was opened meanwhile
        if (!m_state->status().hasOnlineCopy()
            || LargeFileTypes::trackedPatterns(readAttributes(root)).isEmpty()) {
            m_state->setLocks({}); // nothing can be reserved in this project
            return;
        }

        auto locks = std::make_shared<QList<FileLock>>();
        auto answered = std::make_shared<bool>(false);

        // --verify also says which reservations are the user's own.
        const GitCommand verify{{QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--verify"),
                                 QStringLiteral("--json")},
                                root};
        self.addCommand(verify, [locks, answered](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return; // offline, no lock server, or an old git-lfs: the next step tries the plain list
            if (const std::optional<QList<FileLock>> parsed = parseLocks(result.standardOutput)) {
                *locks = *parsed;
                *answered = true;
            }
        });

        // Older lock servers don't know --verify; then GitEase tells the user's own reservations
        // apart by the name they are signed in with.
        self.addAction([this, root, locks, answered](ScriptedGitOperation &step) {
            if (*answered)
                return;
            const QString account = m_onlineAccount;
            const GitCommand plain{{QStringLiteral("lfs"), QStringLiteral("locks"), QStringLiteral("--json")}, root};
            step.addCommand(plain, [locks, account](ScriptedGitOperation &, const GitResult &result) {
                if (!result.succeeded())
                    return;
                std::optional<QList<FileLock>> parsed = parseLocks(result.standardOutput);
                if (!parsed)
                    return;
                for (FileLock &lock : *parsed)
                    lock.mine = !account.isEmpty() && lock.owner.compare(account, Qt::CaseInsensitive) == 0;
                *locks = *parsed;
            });
        });

        self.addAction([this, root, locks](ScriptedGitOperation &) {
            if (m_state->root() == root)
                m_state->setLocks(*locks);
        });
    });
}

GitOperation *GitService::refreshLocks()
{
    auto *operation = newOperation(tr("Checking which files are reserved"));
    if (!m_state->isOpen()) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    addLockSteps(*operation, m_state->root());
    return enqueue(operation);
}

GitOperation *GitService::lockFile(const QString &path)
{
    const QString description = tr("Reserving \"%1\"").arg(path);
    if (const std::optional<UserFacingError> blocked = blockedBeforeReserving())
        return enqueue(blockedOperation(description, *blocked));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("lock")}, path));
    addLockSteps(*operation, root);
    return enqueue(operation);
}

GitOperation *GitService::unlockFile(const QString &path)
{
    const QString description = tr("Giving \"%1\" back").arg(path);
    if (const std::optional<UserFacingError> blocked = blockedBeforeReserving())
        return enqueue(blockedOperation(description, *blocked));

    const FileLock *lock = lockFor(m_state->locks(), path);
    if (lock && !lock->mine) {
        return enqueue(blockedOperation(description, notAllowed(tr("This file is reserved by %1").arg(lock->owner),
            tr("Only the person who reserved a file can give it back."),
            tr("Ask %1 to release it when they're done.").arg(lock->owner))));
    }

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    // Never forced: a reservation somebody else holds stays where it is.
    operation->addCommand(literalPathCommand(root, {QStringLiteral("lfs"), QStringLiteral("unlock")}, path));
    addLockSteps(*operation, root);
    return enqueue(operation);
}

std::optional<UserFacingError> GitService::blockedBeforeReserving() const
{
    if (!m_state->isOpen()) {
        return notAllowed(tr("Open a project first"),
                          tr("Files are reserved inside the project they belong to."));
    }
    if (!m_state->status().hasOnlineCopy()) {
        return notAllowed(tr("This project isn't online yet"),
                          tr("Reserving a file tells the people you work with to leave it alone, so the project "
                             "has to be online first."),
                          tr("Choose \"Publish to GitHub\" first."));
    }
    return std::nullopt;
}

} // namespace gitease::core
