#pragma once

#include "core/model/PutAsideEntry.h"
#include "core/model/Timeline.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

// One version as a card in "All versions": its own snapshots and a few plain facts, no lines or arrows.
struct VersionCard {
    QString name;
    int colorIndex = 0;
    bool isCurrent = false;
    bool exists = true;        // false: deleted after it was brought into another version
    QList<int> rows;           // timeline rows that belong to this version (snapshots and kept work), newest first
    QString startedFrom;       // the version it started from, if known
    QString startedAtSubject;  // the snapshot it started from
    QDateTime startedAt;
    QStringList broughtInto;   // versions its snapshots were brought into
    int notInCurrent = 0;      // snapshots the current version doesn't have yet
    bool mergedIntoCurrent = false;
};

// Groups an all-versions timeline into cards: the current version first, then the other versions (most
// recently changed first), then deleted versions. Versions without snapshots of their own still get a card.
QList<VersionCard> buildVersionCards(const Timeline &timeline, const QList<VersionInfo> &versions);

} // namespace gitease::core
