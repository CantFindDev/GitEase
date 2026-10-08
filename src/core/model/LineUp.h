#pragma once

#include <QSet>
#include <functional>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// Lining several versions up (docs/03): everything each of them has is brought into the version
/// being worked on, one after the other, then every one of them moves to that same snapshot and,
/// when the project is online, all are uploaded together. Kept in `gitease.lineuppending` while it
/// waits for decisions, so Finish carries on with the rest.
struct LineUpPlan {
    QStringList versions; ///< every version lined up, the current one first
    QStringList refs;     ///< still to bring in, in order
    QStringList names;    ///< the version each ref belongs to, for the "Brought in" title
    bool upload = false;  ///< upload all of them once they are lined up

    bool isEmpty() const { return versions.isEmpty(); }
    /// One line for the git config.
    QString toText() const;
    /// The plan `text` holds; empty when it holds none.
    static LineUpPlan fromText(const QString &text);
    bool operator==(const LineUpPlan &) const = default;
};

/// What to bring in, in order, to line up `versions` with `current`: the online copy of the current
/// version first, then for each other version its copy on this computer and its online copy, each
/// only when it exists (`refs`: every ref there is, as `for-each-ref` names them). `localBranch` maps
/// a version to the branch that holds it on this computer; `remote` is the server's name. Pure.
LineUpPlan planLineUp(const QStringList &versions, const QString &current, const QSet<QString> &refs,
                      const std::function<QString(const QString &)> &localBranch, const QString &remote, bool upload);

} // namespace gitease::core
