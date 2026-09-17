#pragma once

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

    // Paths in the latest status that differ only by case (problematic on most Windows/Mac disks).
    QList<QStringList> caseCollisions() const { return m_caseCollisions; }

    void open(const QString &root, std::optional<bool> caseSensitive);
    void close();
    void setStatus(RepoStatus status);

signals:
    void opened(const QString &root);
    void closed();
    void statusChanged();

private:
    QString m_root;
    RepoStatus m_status;
    bool m_hasStatus = false;
    std::optional<bool> m_caseSensitive;
    QList<QStringList> m_caseCollisions;
    ChangedFilesModel *m_changedFiles;
};

} // namespace gitease::core
