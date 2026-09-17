#include "core/service/RepositoryState.h"

#include "core/fs/PathUtils.h"
#include "core/model/FileTreeModel.h"

namespace gitease::core {

RepositoryState::RepositoryState(QObject *parent)
    : QObject(parent)
    , m_changedFiles(new FileTreeModel(/*checkable=*/true, this))
{
}

void RepositoryState::open(const QString &root, std::optional<bool> caseSensitive)
{
    m_root = root;
    m_caseSensitive = caseSensitive;
    m_status = {};
    m_hasStatus = false;
    m_caseCollisions.clear();
    m_caseMismatches.clear();
    m_putAside.clear();
    m_locks.clear();
    m_changedFiles->setLocks({}, {}); // no lock marks left over from the project before
    m_changedFiles->setFiles({});
    emit opened(root);
}

void RepositoryState::close()
{
    if (!isOpen())
        return;
    m_root.clear();
    m_status = {};
    m_hasStatus = false;
    m_caseCollisions.clear();
    m_caseMismatches.clear();
    m_putAside.clear();
    m_locks.clear();
    m_changedFiles->setLocks({}, {}); // no lock marks left over from the project before
    m_changedFiles->setFiles({});
    emit closed();
}

void RepositoryState::setStatus(RepoStatus status)
{
    m_status = std::move(status);
    m_hasStatus = true;

    QStringList paths;
    for (const FileChange &file : std::as_const(m_status.files)) {
        paths.append(file.path);
        if (!file.originalPath.isEmpty())
            paths.append(file.originalPath);
    }
    m_caseCollisions = PathUtils::caseOnlyCollisions(paths);

    m_changedFiles->setFiles(m_status.files);
    emit statusChanged();
}

void RepositoryState::setCaseMismatches(QList<CaseMismatch> mismatches)
{
    if (mismatches == m_caseMismatches)
        return;
    m_caseMismatches = std::move(mismatches);
    emit caseMismatchesChanged();
}

void RepositoryState::setPutAside(QList<PutAsideEntry> entries)
{
    if (entries == m_putAside)
        return;
    m_putAside = std::move(entries);
    emit putAsideChanged();
}

void RepositoryState::setLocks(QList<FileLock> locks)
{
    if (locks == m_locks)
        return;
    m_locks = std::move(locks);

    QHash<QString, QString> owners;
    QSet<QString> mine;
    for (const FileLock &lock : std::as_const(m_locks)) {
        owners.insert(lock.path, lock.owner);
        if (lock.mine)
            mine.insert(lock.path);
    }
    m_changedFiles->setLocks(std::move(owners), std::move(mine));
    emit locksChanged();
}

} // namespace gitease::core
