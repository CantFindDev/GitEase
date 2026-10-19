#pragma once

#include <QHash>
#include <QImage>
#include <QString>

namespace gitease::core {
struct UnityMaterial;
}

namespace gitease::ui {

/// Unity keeps a surface's metallic, smoothness and occlusion in its own channels and maps (a
/// metallic map's red and alpha, the base map's alpha, an occlusion map's green, HDRP's mask map),
/// where Qt's PrincipledMaterial reads metalness, roughness and occlusion from channels of maps and
/// multiplies them. These make the one picture Qt needs from Unity's.
namespace SurfaceMap {

/// Whether `material` takes any of these from a texture, so a picture is worth making.
bool needed(const core::UnityMaterial &material);

/// Metalness in red, roughness (one minus smoothness) in green and occlusion in blue, each from
/// `material`'s maps and ranges, its numbers where it has no map; the textures are found through
/// `assets` (UnityMaterials::assetsByGuid). Null when no map could be read. Reads files and may take
/// a while for big textures: run it off the GUI thread.
QImage make(const core::UnityMaterial &material, const QHash<QString, QString> &assets);

} // namespace SurfaceMap
} // namespace gitease::ui
