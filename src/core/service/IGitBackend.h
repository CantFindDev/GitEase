#pragma once

#include "core/model/FolderInspection.h"

#include <QObject>

#include <functional>

namespace gitease::core {

class GitOperation;
class OperationQueue;
class RepositoryState;

// The asynchronous, plain-language repository API the UI talks to.
// Every method returns immediately; the returned operation reports progress and completion.
// Returned operations are valid until the event loop runs after their finished() signal.
class IGitBackend : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual RepositoryState *state() const = 0;
    virtual OperationQueue *queue() const = 0;

    // Works out whether `folder` is a project GitEase can open. Doesn't need an open repository.
    virtual GitOperation *inspectFolder(const QString &folder,
                                        std::function<void(const FolderInspection &)> onResult) = 0;

    // Starts tracking a folder that isn't a repository yet.
    virtual GitOperation *createRepository(const QString &folder) = 0;

    // Makes `root` the current repository and loads its status.
    virtual GitOperation *openRepository(const QString &root) = 0;

    virtual void closeRepository() = 0;

    // Reloads changed files and version info. Repeated calls while one is waiting are merged.
    virtual GitOperation *refreshStatus() = 0;
};

} // namespace gitease::core
