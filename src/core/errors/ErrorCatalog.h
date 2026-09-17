#pragma once

#include "core/errors/UserFacingError.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

// One kind of problem git (or the online service) can report, with a stable code people can search
// for ("GE-408"), plain-language texts and the phrases in git's output that identify it.
struct ErrorEntry {
    QString code;
    UserFacingError::Kind kind = UserFacingError::Kind::Unknown;
    QString topic;       // e.g. "Online", "Files"
    QString title;       // translated
    QString message;     // translated
    QString suggestion;  // translated
    QStringList phrases; // lower-case fragments of git's output; any one identifies the problem
    QStringList keywords; // extra words people might search for
};

// Every known problem, in matching order (more specific first).
class ErrorCatalog {
public:
    static const QList<ErrorEntry> &entries();

    // The first entry whose phrases appear in `output` (case-insensitive), or nullptr.
    static const ErrorEntry *match(const QString &output);

    static const ErrorEntry *find(const QString &code);

    // Entries matching every word of `query` in their code, texts, phrases or keywords.
    static QList<const ErrorEntry *> search(const QString &query);

    // Builds the user-facing error for an entry (without details).
    static UserFacingError toError(const ErrorEntry &entry);
};

} // namespace gitease::core
