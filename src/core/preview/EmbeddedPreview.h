#pragma once

#include <QByteArray>

#include <optional>

class QIODevice;

namespace gitease::core {

/// Pixels read straight out of a file, with no image library involved: 8-bit RGBA, rows from the
/// bottom up, which is how Blender stores them.
struct RawPicture {
    int width = 0;
    int height = 0;
    QByteArray rgba;
};

/// The small picture Photoshop saves inside a .psd or .psb (image resource 1036, or 1033 from
/// before Photoshop 5), as the JPEG bytes it is stored as. Reads only the headers and that resource.
std::optional<QByteArray> psdThumbnail(QIODevice &file);

/// The preview Blender saves inside a .blend (the "TEST" block). Uncompressed files with the
/// classic 12-byte header only; a compressed or newer-format file gives nothing.
std::optional<RawPicture> blendThumbnail(QIODevice &file);

} // namespace gitease::core
