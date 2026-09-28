#include "ui/imageformats/PsdReader.h"

#include <QImageIOPlugin>

namespace gitease::ui {

// Hands Qt the Photoshop reader, so QImage and QImageReader open .psd and .psb like any picture:
// the file tree's thumbnails and the picture comparison need nothing of their own.
class PsdImagePlugin final : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "psd.json")
public:
    // Reading is all GitEase offers; it never writes a Photoshop file.
    Capabilities capabilities(QIODevice *device, const QByteArray &format) const override
    {
        if (format == "psd" || format == "psb")
            return CanRead;
        if (!format.isEmpty() || !device || !device->isOpen())
            return {};
        return PsdHandler::canRead(device) ? CanRead : Capabilities();
    }

    // A fresh reader for one file.
    QImageIOHandler *create(QIODevice *device, const QByteArray &format) const override
    {
        auto *handler = new PsdHandler;
        handler->setDevice(device);
        handler->setFormat(format);
        return handler;
    }
};

} // namespace gitease::ui

#include "PsdPlugin.moc"
