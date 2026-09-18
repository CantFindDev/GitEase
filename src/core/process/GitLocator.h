#pragma once

#include "core/process/GitProcess.h"

#include <QObject>
#include <QStringList>
#include <QVersionNumber>

namespace gitease::core {

struct GitInstallation {
    enum class Status { Found, NotFound, TooOld };

    Status status = Status::NotFound;
    QString gitPath;
    QVersionNumber gitVersion;
    QVersionNumber lfsVersion; // null if Git LFS isn't installed

    bool hasLfs() const { return !lfsVersion.isNull(); }
};

// Finds a working git (and git-lfs) without blocking the UI.
class GitLocator final : public QObject {
    Q_OBJECT
public:
    explicit GitLocator(const platform::IPlatform &platform, QObject *parent = nullptr);

    // Candidate git executables in search order, with OS install-prompt stubs removed.
    QStringList candidates() const;

    void locate();

signals:
    void finished(const gitease::core::GitInstallation &installation);

private:
    void tryNextCandidate();
    void checkLfs(GitInstallation installation);

    const platform::IPlatform &m_platform;
    QStringList m_pending;
    GitInstallation m_bestSoFar; // a git that works but is too old, while a newer one may follow
};

} // namespace gitease::core
