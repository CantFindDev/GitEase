#pragma once

#include "core/model/SnapshotTags.h"

#include <QColor>
#include <QString>

namespace gitease::ui::TagLook {

/// What a convention is called on screen: its word as written into titles ("fix").
QString name(const core::SnapshotTag &tag);
/// The convention's colour: its chosen one, else GitEase's theme colour for its word.
QColor color(const core::SnapshotTag &tag);
/// The hover explanation of GitEase's own words; empty for a team's own.
QString hint(const core::SnapshotTag &tag);
/// The colour `spec` stands for: a palette key's theme colour, or the "#RRGGBB" itself.
QColor resolve(const QString &spec);
/// The plain name of palette key `key` ("orange"), for the colour menus.
QString paletteName(const QString &key);

} // namespace gitease::ui::TagLook
