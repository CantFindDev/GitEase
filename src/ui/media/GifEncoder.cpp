// The one translation unit that compiles gif-h (public domain, third_party/gif-h), which writes the
// animated GIF profile pictures GitEase crops.
#include "ui/media/GifEncoder.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QTemporaryFile>

#include <algorithm>

#include "gif.h"

namespace gitease::ui::GifEncoder {

bool isGif(const QByteArray &bytes)
{
    return bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a");
}

QList<Frame> read(const QByteArray &bytes)
{
    QList<Frame> frames;
    QByteArray copy = bytes;
    QBuffer buffer(&copy);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "gif");
    // A frame says how long it shows once the next is asked for; browsers treat under 20 ms as 100 ms.
    for (QImage image = reader.read(); !image.isNull(); image = reader.read()) {
        const int delay = reader.nextImageDelay();
        frames.append({image, delay < 20 ? 100 : delay});
        if (!reader.canRead())
            break;
    }
    return frames;
}

QByteArray write(const QList<Frame> &frames)
{
    if (frames.isEmpty())
        return {};
    const QSize size = frames.first().image.size();
    // gif-h writes to a file by name: a temporary one, read back and removed.
    QTemporaryFile file(QDir(QDir::tempPath()).filePath(QStringLiteral("gitease-gif-XXXXXX.gif")));
    if (!file.open())
        return {};
    const QByteArray path = QFile::encodeName(file.fileName());
    file.close();
    GifWriter writer{};
    if (!GifBegin(&writer, path.constData(), uint32_t(size.width()), uint32_t(size.height()), 10))
        return {};
    for (const Frame &frame : frames) {
        const QImage rgba = frame.image.scaled(size).convertToFormat(QImage::Format_RGBA8888);
        // GIF counts in hundredths of a second.
        GifWriteFrame(&writer, rgba.constBits(), uint32_t(size.width()), uint32_t(size.height()), uint32_t(std::max(2, frame.delayMs / 10)));
    }
    GifEnd(&writer);
    QFile written(file.fileName());
    return written.open(QIODevice::ReadOnly) ? written.readAll() : QByteArray();
}

} // namespace gitease::ui::GifEncoder
