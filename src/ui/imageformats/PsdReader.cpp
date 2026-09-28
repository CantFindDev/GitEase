#include "ui/imageformats/PsdReader.h"

#include <QIODevice>
#include <QVariant>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace gitease::ui {
namespace {

constexpr int kHeaderBytes = 26;

enum ColorMode : quint16 {
    Bitmap = 0,
    Grayscale = 1,
    Indexed = 2,
    RGB = 3,
    CMYK = 4,
    Multichannel = 7,
    Duotone = 8,
};

struct Header {
    bool big = false; // .psb: wider length fields
    quint16 channels = 0;
    quint32 height = 0;
    quint32 width = 0;
    quint16 depth = 0;
    quint16 mode = 0;
};

// Reads the fixed 26-byte header from the start of `bytes`, or says it is not a Photoshop file.
bool parseHeader(const QByteArray &bytes, Header *header)
{
    if (bytes.size() < kHeaderBytes || !bytes.startsWith("8BPS"))
        return false;
    const auto *data = reinterpret_cast<const uchar *>(bytes.constData());
    const quint16 version = qFromBigEndian<quint16>(data + 4);
    if (version != 1 && version != 2)
        return false;
    header->big = version == 2;
    header->channels = qFromBigEndian<quint16>(data + 12);
    header->height = qFromBigEndian<quint32>(data + 14);
    header->width = qFromBigEndian<quint32>(data + 18);
    header->depth = qFromBigEndian<quint16>(data + 22);
    header->mode = qFromBigEndian<quint16>(data + 24);
    const quint32 maxSide = header->big ? 300000 : 30000;
    return header->channels >= 1 && header->channels <= 56 && header->width >= 1 && header->height >= 1
        && header->width <= maxSide && header->height <= maxSide
        && (header->depth == 1 || header->depth == 8 || header->depth == 16 || header->depth == 32);
}

// Reads exactly `count` bytes, or fails.
bool readExactly(QIODevice *device, void *into, qint64 count)
{
    return device->read(static_cast<char *>(into), count) == count;
}

// Reads a big-endian length field: 4 bytes, or 8 in a .psb where `wide` is set.
bool readLength(QIODevice *device, bool wide, quint64 *length)
{
    uchar bytes[8];
    if (!readExactly(device, bytes, wide ? 8 : 4))
        return false;
    *length = wide ? qFromBigEndian<quint64>(bytes) : qFromBigEndian<quint32>(bytes);
    return true;
}

// Moves past a section of `length` bytes.
bool skip(QIODevice *device, quint64 length)
{
    if (length > quint64(std::numeric_limits<qint64>::max()))
        return false;
    return device->skip(qint64(length)) == qint64(length);
}

// Undoes PackBits, the run-length packing Photoshop uses, into exactly `outSize` bytes.
bool unpackBits(const uchar *in, qsizetype inSize, uchar *out, qsizetype outSize)
{
    qsizetype i = 0;
    qsizetype o = 0;
    while (o < outSize && i < inSize) {
        const int n = static_cast<signed char>(in[i++]);
        if (n >= 0) {
            const qsizetype count = n + 1;
            if (i + count > inSize || o + count > outSize)
                return false;
            std::memcpy(out + o, in + i, size_t(count));
            i += count;
            o += count;
        } else if (n != -128) {
            const qsizetype count = 1 - n;
            if (i >= inSize || o + count > outSize)
                return false;
            std::memset(out + o, in[i++], size_t(count));
            o += count;
        }
    }
    return o == outSize;
}

// One channel's sample brought down to 8 bits, whatever depth the file stores it at.
uchar sampleAt(const uchar *row, quint32 x, quint16 depth)
{
    switch (depth) {
    case 1:
        // A bitmap stores ink: a set bit is black.
        return ((row[x / 8] >> (7 - x % 8)) & 1) ? 0 : 255;
    case 16:
        return row[x * 2]; // the high byte of a big-endian sample
    case 32: {
        const float value = qFromBigEndian<float>(row + x * 4);
        // Photoshop's 32-bit documents are linear light; a gamma of 2.2 keeps them from looking dark.
        const float encoded = std::pow(std::clamp(value, 0.0f, 1.0f), 1.0f / 2.2f);
        return uchar(std::lround(encoded * 255.0f));
    }
    default:
        return row[x];
    }
}

} // namespace

bool PsdHandler::canRead() const
{
    if (!canRead(device()))
        return false;
    setFormat(device()->peek(6).at(5) == 2 ? "psb" : "psd");
    return true;
}

bool PsdHandler::canRead(QIODevice *device)
{
    if (!device)
        return false;
    Header header;
    return parseHeader(device->peek(kHeaderBytes), &header);
}

QSize PsdHandler::peekSize(QIODevice *device)
{
    Header header;
    if (!device || !parseHeader(device->peek(kHeaderBytes), &header))
        return {};
    return QSize(int(header.width), int(header.height));
}

bool PsdHandler::read(QImage *image)
{
    *image = decode(device());
    return !image->isNull();
}

bool PsdHandler::supportsOption(ImageOption option) const
{
    return option == Size;
}

QVariant PsdHandler::option(ImageOption option) const
{
    if (option == Size)
        return peekSize(device());
    return {};
}

QImage PsdHandler::decode(QIODevice *device)
{
    if (!device)
        return {};
    Header header;
    if (!parseHeader(device->read(kHeaderBytes), &header))
        return {};

    // Colour mode data: the palette of an indexed picture, nothing anyone needs otherwise.
    quint64 length = 0;
    if (!readLength(device, false, &length) || length > (1u << 20))
        return {};
    const QByteArray palette = device->read(qint64(length));
    if (quint64(palette.size()) != length)
        return {};
    // Image resources, then the layers themselves: the flattened copy comes after both.
    if (!readLength(device, false, &length) || !skip(device, length))
        return {};
    if (!readLength(device, header.big, &length) || !skip(device, length))
        return {};

    uchar compressionBytes[2];
    if (!readExactly(device, compressionBytes, 2))
        return {};
    const quint16 compression = qFromBigEndian<quint16>(compressionBytes);
    if (compression > 1)
        return {}; // zip-packed flattened copies are not something Photoshop writes

    int colorChannels = 0;
    switch (header.mode) {
    case Bitmap:
    case Grayscale:
    case Indexed:
    case Duotone:
    case Multichannel:
        colorChannels = 1;
        break;
    case RGB:
        colorChannels = 3;
        break;
    case CMYK:
        colorChannels = 4;
        break;
    default:
        return {}; // Lab: rare, and drawing it wrongly is worse than not drawing it
    }
    if (header.channels < colorChannels || (header.mode == Bitmap && header.depth != 1))
        return {};
    // The first channel after the colour ones is the transparency of the flattened picture.
    const bool hasAlpha = header.mode != Bitmap && header.mode != Indexed && header.mode != Multichannel
        && header.channels > colorChannels;
    const int used = colorChannels + (hasAlpha ? 1 : 0);

    QImage result;
    if (!QImageIOHandler::allocateImage(QSize(int(header.width), int(header.height)),
                                        hasAlpha ? QImage::Format_ARGB32 : QImage::Format_RGB32, &result))
        return {};

    const qsizetype rowBytes = header.depth == 1 ? (qsizetype(header.width) + 7) / 8
                                                 : qsizetype(header.width) * (header.depth / 8);
    const quint32 rows = header.height;

    // RLE starts with the packed length of every row of every channel.
    std::vector<quint32> packedLengths;
    if (compression == 1) {
        const int fieldBytes = header.big ? 4 : 2;
        const qsizetype count = qsizetype(rows) * header.channels;
        const QByteArray table = device->read(count * fieldBytes);
        if (table.size() != count * fieldBytes)
            return {};
        packedLengths.resize(size_t(count));
        const auto *data = reinterpret_cast<const uchar *>(table.constData());
        for (qsizetype i = 0; i < count; ++i) {
            packedLengths[size_t(i)] = header.big ? qFromBigEndian<quint32>(data + i * 4)
                                                  : qFromBigEndian<quint16>(data + i * 2);
        }
    }

    // Channels are stored one whole plane after another; only the ones drawn are kept.
    std::vector<std::vector<uchar>> planes(size_t(used), std::vector<uchar>(size_t(header.width) * rows));
    std::vector<uchar> row(static_cast<size_t>(rowBytes));
    QByteArray packed;
    for (int channel = 0; channel < used; ++channel) {
        for (quint32 y = 0; y < rows; ++y) {
            if (compression == 0) {
                if (!readExactly(device, row.data(), rowBytes))
                    return {};
            } else {
                const quint32 size = packedLengths[size_t(channel) * rows + y];
                packed = device->read(size);
                if (quint32(packed.size()) != size
                    || !unpackBits(reinterpret_cast<const uchar *>(packed.constData()), packed.size(), row.data(),
                                   rowBytes))
                    return {};
            }
            uchar *plane = planes[size_t(channel)].data() + size_t(y) * header.width;
            for (quint32 x = 0; x < header.width; ++x)
                plane[x] = sampleAt(row.data(), x, header.depth);
        }
    }

    const auto *paletteBytes = reinterpret_cast<const uchar *>(palette.constData());
    const bool paletteOk = palette.size() >= 768;
    for (quint32 y = 0; y < rows; ++y) {
        auto *out = reinterpret_cast<QRgb *>(result.scanLine(int(y)));
        const size_t offset = size_t(y) * header.width;
        for (quint32 x = 0; x < header.width; ++x) {
            const size_t i = offset + x;
            const int alpha = hasAlpha ? planes[size_t(colorChannels)][i] : 255;
            int r = 0;
            int g = 0;
            int b = 0;
            if (header.mode == RGB) {
                r = planes[0][i];
                g = planes[1][i];
                b = planes[2][i];
            } else if (header.mode == CMYK) {
                // Stored inverted: 255 means no ink.
                const int k = planes[3][i];
                r = planes[0][i] * k / 255;
                g = planes[1][i] * k / 255;
                b = planes[2][i] * k / 255;
            } else if (header.mode == Indexed && paletteOk) {
                const uchar index = planes[0][i];
                r = paletteBytes[index];
                g = paletteBytes[256 + index];
                b = paletteBytes[512 + index];
            } else {
                r = g = b = planes[0][i];
            }
            out[x] = qRgba(r, g, b, alpha);
        }
    }
    return result;
}

} // namespace gitease::ui
