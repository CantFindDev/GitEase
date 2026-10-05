#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// One commit as `git cat-file commit` prints it: what fixing a snapshot's wording copies over
/// unchanged into the new commit (docs/03, Renaming a commit message, Case A).
struct CommitObject {
    QString tree;
    QStringList parents;
    QString authorName;
    QString authorEmail;
    QString authorDate; ///< Git's own form, "<seconds> <zone>", as GIT_AUTHOR_DATE takes it
    QByteArray message; ///< exactly as stored, line ends included

    bool operator==(const CommitObject &) const = default;
};

/// The commit in `raw` (`cat-file commit` output), or nothing when it doesn't look like one.
std::optional<CommitObject> parseCommitObject(const QByteArray &raw);

} // namespace gitease::core
