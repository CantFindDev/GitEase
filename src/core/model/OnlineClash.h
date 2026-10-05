#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// A file someone changed online while this person has been working on it too (docs/08,
/// advisory warnings). Not a conflict yet: one is likely at the next sync.
struct OnlineClash {
    QString path;
    QString person;   ///< who changed it online most recently
    QDateTime when;   ///< when they did
    bool unsaved = false; ///< the local change is still unsaved (otherwise it is in a snapshot not uploaded yet)

    bool operator==(const OnlineClash &) const = default;
};

/// The files in `changedOnline` that are also in `unsaved` or `unpublished`, in the order of
/// `changedOnline`, without people or times yet. Paths compare exactly; the lists are repo-relative.
inline QList<OnlineClash> findOnlineClashes(const QStringList &changedOnline, const QStringList &unsaved,
                                            const QStringList &unpublished)
{
    const QSet<QString> unsavedSet(unsaved.cbegin(), unsaved.cend());
    const QSet<QString> unpublishedSet(unpublished.cbegin(), unpublished.cend());
    QList<OnlineClash> clashes;
    for (const QString &path : changedOnline) {
        const bool isUnsaved = unsavedSet.contains(path);
        if (isUnsaved || unpublishedSet.contains(path)) {
            OnlineClash clash;
            clash.path = path;
            clash.unsaved = isUnsaved;
            clashes.append(clash);
        }
    }
    return clashes;
}

} // namespace gitease::core
