#pragma once

#include <QImage>
#include <QImageIOHandler>
#include <QSize>

class QIODevice;

namespace gitease::ui {

// Reads the flattened picture every Photoshop document (.psd, and .psb for the big ones) carries
// after its layers. Qt has no reader for it, and without one a designer's main file shows as a size.
class PsdHandler final : public QImageIOHandler {
public:
    // True when the device holds a Photoshop document; nothing is consumed.
    bool canRead() const override;
    // Decodes the flattened picture into `image`.
    bool read(QImage *image) override;
    // Only the size is known before decoding, which is what thumbnails ask for.
    bool supportsOption(ImageOption option) const override;
    // The picture's size, read from the header alone.
    QVariant option(ImageOption option) const override;

    // True when `device` starts like a Photoshop document; nothing is consumed.
    static bool canRead(QIODevice *device);
    // The picture's width and height from the header alone, or an invalid size.
    static QSize peekSize(QIODevice *device);
    // Decodes the flattened picture. A null image means the file is damaged or uses a colour mode
    // GitEase does not draw (Lab); either way the caller falls back to "no preview".
    static QImage decode(QIODevice *device);
};

} // namespace gitease::ui
