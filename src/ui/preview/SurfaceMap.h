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
/// lays detail maps over the surface at a tiling of their own, and can turn a greyscale picture into
/// a normal map on import, where Qt's materials read each part from one map at the base map's
/// tiling. These make the pictures Qt needs from Unity's, each laid out like the base map.
namespace SurfaceMap {

/// Whether `material` takes anything from a texture that needs one of these pictures, so making
/// them is worth a trip to the background.
bool needed(const core::UnityMaterial &material);

/// Metalness in red, roughness (one minus smoothness) in green and occlusion in blue, each from
/// `material`'s maps and ranges, its numbers where it has no map; for the Specular workflow green
/// holds the smoothness itself, the way Qt's glossiness reads it. HDRP's detail map changes the
/// smoothness where its mask lets it. The textures are found through `assets`
/// (UnityMaterials::assetsByGuid). Null when no map could be read. Reads files and may take a
/// while for big textures: run it off the GUI thread.
QImage make(const core::UnityMaterial &material, const QHash<QString, QString> &assets);

/// The base map with the detail albedo laid over it where the detail mask lets it (white where the
/// material has no base map). Null when there is no detail albedo to lay over. Reads files: off
/// the GUI thread.
QImage base(const core::UnityMaterial &material, const QHash<QString, QString> &assets);

/// The normal map as Unity draws it: made from a greyscale picture or with green turned over when
/// its .meta says so, scaled by its strength, with the detail normal blended in. Null when the
/// file can be shown as it is. Reads files: off the GUI thread.
QImage normal(const core::UnityMaterial &material, const QHash<QString, QString> &assets);

} // namespace SurfaceMap
} // namespace gitease::ui
