#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/RepoStatus.h"

#include <QObject>

#include <optional>

namespace gitease::core {

class ChangedFilesModel;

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
    ChangedFilesModel *changedFiles() const { return m_changedFiles; }

    // Changed paths that differ only by case (problematic on most Windows/Mac disks).
    QList<QStringList> caseCollisions() const { return m_caseCollisions; }

    // Tracked files renamed on disk only by capital letters, which Git can't see on this disk.
    QList<CaseMismatch> caseMismatches() const { return m_caseMismatches; }

    void open(const QString &root, std::optional<bool> caseSensitive);
    void close();
    void setStatus(RepoStatus status);
    void setCaseMismatches(QList<CaseMismatch> mismatches);

signals:
    void opened(const QString &root);
    void closed();
    void statusChanged();
    void caseMismatchesChanged();

private:
    QString m_root;
    RepoStatus m_status;
    bool m_hasStatus = false;
    std::optional<bool> m_caseSensitive;
    QList<QStringList> m_caseCollisions;
    QList<CaseMismatch> m_caseMismatches;
    ChangedFilesModel *m_changedFiles;
};

} // namespace gitease::core
