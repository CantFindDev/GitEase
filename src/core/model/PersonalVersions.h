#pragma once

#include <QString>
#include <QStringList>

namespace gitease::core {

/// Each person's own local copy of every version (docs/03, "Your own copy of each version"):
/// `gitease/<id>/<version>`, never pushed. Sync is the only thing that writes to the shared version,
/// by pushing the copy onto it. Pure: names only.
namespace PersonalVersions {

/// "gitease/<id>/" for the person with `id`.
QString prefix(const QString &id);

/// The local branch that is `id`'s copy of `version`; `version` itself when `id` is empty.
QString localBranch(const QString &id, const QString &version);

/// The version a local branch stands for: "main" for "gitease/<id>/main" and for a plain "main"
/// (a branch not adopted yet); empty for someone else's copy ("gitease/<other>/main").
QString versionOf(const QString &id, const QString &branch);

/// Whether `branch` is anybody's personal copy.
bool isPersonal(const QString &branch);

/// A readable id for a person named `name` ("Ada Lovelace" → "ada-lovelace"); "me" when nothing usable is left.
QString idFor(const QString &name);

/// The branches among `branches` that still need adopting into `id`'s copies: every one that isn't
/// anyone's personal copy yet and whose copy doesn't exist already. In the order given.
QStringList toAdopt(const QString &id, const QStringList &branches);

} // namespace PersonalVersions

} // namespace gitease::core
