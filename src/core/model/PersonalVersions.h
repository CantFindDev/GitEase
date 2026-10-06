#pragma once

#include <QString>
#include <QStringList>

namespace gitease::core {

/// Each person's own local copy of every version (docs/03, "Your own copy of each version"):
/// `gitease/<id>/<version>`, never pushed. Sync is the only thing that writes to the shared version,
/// by pushing the copy onto it. A project on several servers (docs/14) keeps each server's copies
/// apart: the first server ("origin") keeps the names above, any other is `gitease/<id>@<server>/<version>`.
/// Pure: names only.
namespace PersonalVersions {

/// The server whose copies keep the original names.
inline constexpr QLatin1StringView kFirstServer{"origin"};

/// "gitease/<id>/" for the person with `id` on the first server, "gitease/<id>@<server>/" on another.
QString prefix(const QString &id, const QString &server = QString(kFirstServer));

/// The local branch that is `id`'s copy of `version` on `server`; `version` itself when `id` is
/// empty (and the server is the first one).
QString localBranch(const QString &id, const QString &version, const QString &server = QString(kFirstServer));

/// The version a local branch stands for on `server`: "main" for "gitease/<id>/main" and for a plain
/// "main" (a branch not adopted yet) on the first server, "main" for "gitease/<id>@<server>/main" on
/// another; empty for someone else's copy or another server's.
QString versionOf(const QString &id, const QString &branch, const QString &server = QString(kFirstServer));

/// Whether `branch` is anybody's personal copy.
bool isPersonal(const QString &branch);

/// A readable id for a person named `name` ("Ada Lovelace" → "ada-lovelace"); "me" when nothing usable is left.
QString idFor(const QString &name);

/// The branches among `branches` that still need adopting into `id`'s copies: every one that isn't
/// anyone's personal copy yet and whose copy doesn't exist already. In the order given.
QStringList toAdopt(const QString &id, const QStringList &branches);

} // namespace PersonalVersions

} // namespace gitease::core
