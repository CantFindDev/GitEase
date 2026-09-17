#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/FileLock.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/RepoStatus.h"

#include <QObject>

#include <optional>

namespace gitease::core {

class FileTreeModel;

// The last known state of the open repository. Updated only by the backend.
class RepositoryState final : public QObject {
    Q_OBJECT
public:
    explicit RepositoryState(QObject *parent = nullptr);

    bool isOpen() const { return !m_root.isEmpty(); }
    QString root() const { return m_root; }
    const RepoStatus &status() const { return m_status; }
    bool hasStatus() const { return m_hasStatus; }
    std::optional<bool> caseSensitive() const { return m_caseSensitive; }
    FileTreeModel *changedFiles() const { return m_changedFiles; }

    // Changed paths that differ only by case (problematic on most Windows/Mac disks).
    QList<QStringList> caseCollisions() const { return m_caseCollisions; }

    // Tracked files renamed on disk only by capital letters, which Git can't see on this disk.
    QList<CaseMismatch> caseMismatches() const { return m_caseMismatches; }

    // Put-aside work and safety backups, newest first. Refreshed together with the status.
    const QList<PutAsideEntry> &putAside() const { return m_putAside; }

    // Files somebody has reserved in the online copy (only projects using Git LFS have these).
    const QList<FileLock> &locks() const { return m_locks; }

    void open(const QString &root, std::optional<bool> caseSensitive);
    void close();
    void setStatus(RepoStatus status);
    void setCaseMismatches(QList<CaseMismatch> mismatches);
    void setPutAside(QList<PutAsideEntry> entries);
    void setLocks(QList<FileLock> locks);

signals:
    void opened(const QString &root);
    void closed();
    void statusChanged();
    void caseMismatchesChanged();
    void putAsideChanged();
    void locksChanged();

private:
    QString m_root;
    RepoStatus m_status;
    bool m_hasStatus = false;
    std::optional<bool> m_caseSensitive;
    QList<QStringList> m_caseCollisions;
    QList<CaseMismatch> m_caseMismatches;
    QList<PutAsideEntry> m_putAside;
    QList<FileLock> m_locks;
    FileTreeModel *m_changedFiles;
};

} // namespace gitease::core
