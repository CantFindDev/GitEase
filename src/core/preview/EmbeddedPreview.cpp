#include "core/preview/EmbeddedPreview.h"

#include <QIODevice>
#include <QtEndian>

#include <algorithm>
#include <cstdlib>

namespace gitease::core {
namespace {

/// The largest thumbnail either format could reasonably carry; anything bigger is a damaged file.
constexpr qint64 kMaxThumbnailBytes = 16 * 1024 * 1024;
/// How far into a .blend the preview is looked for; Blender writes it among the first blocks.
constexpr qint64 kBlendSearchBytes = 64 * 1024 * 1024;
/// Photoshop's thumbnail resources: 1036 today, 1033 before Photoshop 5.
constexpr quint16 kPsdThumbnail = 1036;
constexpr quint16 kPsdOldThumbnail = 1033;
/// The fixed header in front of the JPEG inside a thumbnail resource.
constexpr int kPsdThumbnailHeader = 28;
/// The tag every Unreal package starts with, little-endian.
constexpr quint32 kUnrealPackageTag = 0x9E2A83C1;
/// How far into an Unreal package the thumbnail is looked for; it sits in the package header.
constexpr qint64 kUnrealSearchBytes = 16 * 1024 * 1024;
/// How much of an Unreal package is read at a time while looking for its class.
constexpr qint64 kUnrealClassChunk = 256 * 1024;
/// The largest side the Unreal editor saves a thumbnail at, with room to spare.
constexpr qint32 kUnrealMaxSide = 4096;

/// Reads exactly `count` bytes, or nothing.
std::optional<QByteArray> readExactly(QIODevice &file, qint64 count)
{
    if (count < 0 || count > kMaxThumbnailBytes)
        return std::nullopt;
    QByteArray bytes = file.read(count);
    if (bytes.size() != count)
        return std::nullopt;
    return bytes;
}

/// A big-endian unsigned number the size of `T`, or nothing at the end of the file.
template <typename T>
std::optional<T> readBig(QIODevice &file)
{
    char raw[sizeof(T)];
    if (file.read(raw, sizeof(T)) != qint64(sizeof(T)))
        return std::nullopt;
    return qFromBigEndian<T>(raw);
}

} // namespace

std::optional<QByteArray> psdThumbnail(QIODevice &file)
{
    const QByteArray header = file.read(26);
    if (header.size() != 26 || !header.startsWith("8BPS"))
        return std::nullopt;
    const quint16 version = qFromBigEndian<quint16>(header.constData() + 4);
    if (version != 1 && version != 2)
        return std::nullopt;
    const std::optional<quint32> colourModeLength = readBig<quint32>(file);
    if (!colourModeLength || !file.seek(file.pos() + *colourModeLength))
        return std::nullopt;
    const std::optional<quint32> resourcesLength = readBig<quint32>(file);
    if (!resourcesLength)
        return std::nullopt;
    const qint64 end = file.pos() + *resourcesLength;
    while (file.pos() + 12 <= end) {
        const QByteArray signature = file.read(4);
        const std::optional<quint16> id = readBig<quint16>(file);
        const std::optional<quint8> nameLength = readBig<quint8>(file);
        if (signature != "8BIM" || !id || !nameLength)
            return std::nullopt;
        const int namePadded = ((*nameLength + 1) % 2 == 0) ? *nameLength : *nameLength + 1;
        if (!file.seek(file.pos() + namePadded))
            return std::nullopt;
        const std::optional<quint32> size = readBig<quint32>(file);
        if (!size)
            return std::nullopt;
        const qint64 next = file.pos() + *size + (*size % 2);
        if ((*id == kPsdThumbnail || *id == kPsdOldThumbnail) && *size > quint32(kPsdThumbnailHeader)) {
            if (!file.seek(file.pos() + kPsdThumbnailHeader))
                return std::nullopt;
            return readExactly(file, qint64(*size) - kPsdThumbnailHeader);
        }
        if (!file.seek(next))
            return std::nullopt;
    }
    return std::nullopt;
}

std::optional<RawPicture> blendThumbnail(QIODevice &file)
{
    const QByteArray header = file.read(12);
    if (header.size() != 12 || !header.startsWith("BLENDER"))
        return std::nullopt;
    const char pointerCode = header.at(7);
    const char endianCode = header.at(8);
    if ((pointerCode != '_' && pointerCode != '-') || (endianCode != 'v' && endianCode != 'V'))
        return std::nullopt;
    const int pointerSize = pointerCode == '_' ? 4 : 8;
    const bool little = endianCode == 'v';
    const auto number = [little](const char *bytes) {
        return little ? qFromLittleEndian<qint32>(bytes) : qFromBigEndian<qint32>(bytes);
    };
    const int blockHeader = 16 + pointerSize;
    while (file.pos() < kBlendSearchBytes) {
        const QByteArray block = file.read(blockHeader);
        if (block.size() != blockHeader)
            return std::nullopt;
        const QByteArray code = block.left(4);
        const qint32 length = number(block.constData() + 4);
        if (code == "ENDB" || length < 0)
            return std::nullopt;
        if (code == "TEST") {
            const std::optional<QByteArray> data = readExactly(file, length);
            if (!data || data->size() < 8)
                return std::nullopt;
            RawPicture picture;
            picture.width = number(data->constData());
            picture.height = number(data->constData() + 4);
            const qint64 pixels = qint64(picture.width) * picture.height * 4;
            if (picture.width <= 0 || picture.height <= 0 || pixels > data->size() - 8)
                return std::nullopt;
            picture.rgba = data->mid(8, pixels);
            return picture;
        }
        if (!file.seek(file.pos() + length))
            return std::nullopt;
    }
    return std::nullopt;
}

std::optional<QByteArray> unrealThumbnail(QIODevice &file)
{
    const QByteArray head = file.read(kUnrealSearchBytes);
    if (head.size() < 4 || qFromLittleEndian<quint32>(head.constData()) != kUnrealPackageTag)
        return std::nullopt;
    const QByteArray png("\x89PNG\r\n\x1a\n", 8);
    const QByteArray jpeg("\xff\xd8\xff", 3);
    qsizetype from = 16;
    while (true) {
        const qsizetype pngAt = head.indexOf(png, from);
        const qsizetype jpegAt = head.indexOf(jpeg, from);
        const qsizetype at = pngAt < 0 ? jpegAt : jpegAt < 0 ? pngAt : std::min(pngAt, jpegAt);
        if (at < 0)
            return std::nullopt;
        const char *fields = head.constData() + at - 12;
        const qint32 width = qFromLittleEndian<qint32>(fields);
        const qint32 height = qFromLittleEndian<qint32>(fields + 4);
        const qint32 size = qFromLittleEndian<qint32>(fields + 8);
        if (width > 0 && width <= kUnrealMaxSide && height != 0 && std::abs(height) <= kUnrealMaxSide && size > 3
            && size <= head.size() - at)
            return head.mid(at, size);
        from = at + 1;
    }
}

std::optional<QString> unrealAssetClass(QIODevice &file)
{
    QByteArray head = file.read(kUnrealClassChunk);
    if (head.size() < 4 || qFromLittleEndian<quint32>(head.constData()) != kUnrealPackageTag)
        return std::nullopt;
    const QByteArray script("/Script/");
    qsizetype from = 4;
    while (true) {
        const qsizetype at = head.indexOf(script, from);
        if (at < 0 || at + 300 > head.size()) {
            if (head.size() >= kUnrealSearchBytes || file.atEnd()) {
                if (at < 0)
                    return std::nullopt;
            } else {
                from = std::max<qsizetype>(4, head.size() - 300);
                head += file.read(kUnrealClassChunk);
                continue;
            }
        }
        from = at + 1;
        if (at < 4)
            continue;
        const qint32 length = qFromLittleEndian<qint32>(head.constData() + at - 4);
        if (length <= qint32(script.size()) || length > 256 || at + length > head.size() || head.at(at + length - 1) != '\0')
            continue;
        const QByteArray name = head.mid(at, length - 1);
        const qsizetype dot = name.lastIndexOf('.');
        if (dot <= script.size())
            continue;
        const QByteArray className = name.mid(dot + 1);
        const bool plain = !className.isEmpty() && std::all_of(className.cbegin(), className.cend(), [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        });
        if (plain)
            return QString::fromLatin1(className);
    }
}

} // namespace gitease::core
