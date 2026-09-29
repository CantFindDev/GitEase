#pragma once

#include <QList>
#include <QString>

namespace gitease::core {

/// Where a screen's movable region (the Content Viewer) sits relative to its fixed one. These four
/// are the only arrangements a screen can have: regions are moved, never added, floated or hidden.
enum class RegionSlot { Right, Bottom, Left, Top };

/// How one screen is arranged: where the movable region sits and how the room is split.
struct RegionArrangement {
    RegionSlot slot = RegionSlot::Right;
    QList<int> sizes; ///< the splitter's sizes, primary region first; empty = the screen's default split

    bool operator==(const RegionArrangement &) const = default;
};

/// Whether the two regions sit side by side (Right, Left) rather than one above the other.
bool isSideBySide(RegionSlot slot);

/// Whether the movable region comes first in reading order (Left, Top).
bool movableComesFirst(RegionSlot slot);

/// The word a slot is saved as ("right", "bottom", "left", "top").
QString slotName(RegionSlot slot);

/// Writes an arrangement the way readArrangement reads it back ("bottom|420,380").
QString writeArrangement(const RegionArrangement &arrangement);

/// Reads a saved arrangement. Anything that is not exactly one of the four slots with at most two
/// positive sizes (a hand-edited value, or a layout saved by the old docking system) gives
/// `fallback` with the default split, so no saved value can produce anything but a known layout.
RegionArrangement readArrangement(const QString &saved, RegionSlot fallback = RegionSlot::Right);

} // namespace gitease::core
