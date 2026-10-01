#include "core/model/FileBadges.h"

namespace gitease::core {

QList<FileBadge> badgesFor(const FileFacts &facts)
{
    QList<FileBadge> badges;
    if (facts.noteCount > 0)
        badges.append({FileBadge::Kind::Notes, facts.noteCount, {}, false});
    if (!facts.lockOwner.isEmpty())
        badges.append({FileBadge::Kind::Reserved, 0, facts.lockOwner, facts.lockIsMine});
    if (facts.storedSeparately)
        badges.append({FileBadge::Kind::StoredSeparately, 0, {}, false});
    return badges;
}

bool looksDecayed(const FileFacts &facts)
{
    return !facts.lockOwner.isEmpty() && !facts.lockIsMine;
}

} // namespace gitease::core
