#include "ui/preview/ThumbnailService.h"

#include "core/preview/EmbeddedPreview.h"
#include "core/preview/FileKinds.h"
#include "platform/IPlatform.h"
#include "ui/preview/ModelThumbnailer.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QGuiApplication>
#include <QImageReader>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace gitease::ui {
namespace {

/// Thumbnails kept in memory, and how long a kept one is trusted before its file is looked at again.
constexpr int kMemoryEntries = 300;
constexpr qint64 kRecheckMs = 2000;
/// Requests waiting beyond this are dropped oldest first: rows scrolled away long ago.
constexpr qsizetype kMaxQueued = 256;
/// Worker threads, so thumbnails never compete with git for the whole machine.
constexpr int kThreads = 2;
/// 3D models bigger than this are not drawn for a thumbnail: importing one stalls the window.
constexpr qint64 kMaxModelBytes = 48 * 1024 * 1024;
/// Files bigger than this are not decoded by Qt for a thumbnail.
constexpr qint64 kMaxDecodeBytes = 64 * 1024 * 1024;
/// The disk cache's limit.
constexpr qint64 kMaxDiskBytes = 256LL * 1024 * 1024;

/// A file's size and time of last change folded into one number, so an edited file is made again.
qint64 stampOf(const QFileInfo &info)
{
    return info.lastModified().toMSecsSinceEpoch() * 31 + info.size();
}

/// The preview the file carries inside itself, for the formats that have one.
QImage embeddedPicture(const QString &path)
{
    const QString ending = core::fileEnding(path);
    const bool unreal = ending == QLatin1StringView("uasset") || ending == QLatin1StringView("umap");
    if (!unreal && ending != QLatin1StringView("psd") && ending != QLatin1StringView("psb") && ending != QLatin1StringView("blend"))
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (unreal) {
        const std::optional<QByteArray> picture = core::unrealThumbnail(file);
        return picture ? QImage::fromData(*picture) : QImage();
    }
    if (ending == QLatin1StringView("blend")) {
        const std::optional<core::RawPicture> raw = core::blendThumbnail(file);
        if (!raw)
            return {};
        const QImage image(reinterpret_cast<const uchar *>(raw->rgba.constData()), raw->width, raw->height,
                           QImage::Format_RGBA8888);
        return image.mirrored();
    }
    const std::optional<QByteArray> jpeg = core::psdThumbnail(file);
    return jpeg ? QImage::fromData(*jpeg) : QImage();
}

/// Anything Qt reads, decoded straight to about `side` pixels.
QImage decodedPicture(const QString &path, int side)
{
    if (QFileInfo(path).size() > kMaxDecodeBytes)
        return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!reader.canRead())
        return {};
    const QSize source = reader.size();
    if (source.isValid() && (source.width() > side || source.height() > side))
        reader.setScaledSize(source.scaled(side, side, Qt::KeepAspectRatio));
    return reader.read();
}

/// The operating system's thumbnail as an image.
QImage systemPicture(const platform::IPlatform *platform, const QString &path, int side)
{
    if (!platform)
        return {};
    const std::optional<platform::SystemPicture> picture = platform->systemThumbnail(path, side);
    if (!picture || picture->pixels.size() < qsizetype(picture->width) * picture->height * 4)
        return {};
    return QImage(reinterpret_cast<const uchar *>(picture->pixels.constData()), picture->width, picture->height,
                  QImage::Format_ARGB32_Premultiplied)
        .copy();
}

/// A made thumbnail, and the kind of an Unreal asset (empty for other files).
struct Made {
    QImage image;
    QString unrealKind;
};

/// The kind of the Unreal asset at `path`, from its package header.
QString unrealKindAt(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const std::optional<QString> assetClass = core::unrealAssetClass(file);
    return core::unrealKindOf(assetClass.value_or(QString()));
}

/// Makes the thumbnail on a worker thread, reading and filling the disk cache at `diskFile`.
QImage makeImage(const QString &path, int side, const platform::IPlatform *platform, const QString &diskFile)
{
    if (!diskFile.isEmpty() && QFileInfo::exists(diskFile)) {
        const QImage cached(diskFile);
        if (!cached.isNull())
            return cached;
    }
    QImage image = embeddedPicture(path);
    if (image.isNull())
        image = decodedPicture(path, side);
    if (image.isNull())
        image = systemPicture(platform, path, side);
    if (image.isNull())
        return {};
    if (image.width() > side || image.height() > side)
        image = image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!diskFile.isEmpty()) {
        QDir().mkpath(QFileInfo(diskFile).path());
        image.save(diskFile, "PNG");
    }
    return image;
}

/// The thumbnail and, for an Unreal package, its kind.
Made makeThumbnail(const QString &path, int side, const platform::IPlatform *platform, const QString &diskFile)
{
    Made made{makeImage(path, side, platform, diskFile), {}};
    if (core::isUnrealAsset(path))
        made.unrealKind = unrealKindAt(path);
    return made;
}

} // namespace

ThumbnailService &ThumbnailService::instance()
{
    static ThumbnailService *service = new ThumbnailService(qApp);
    return *service;
}

ThumbnailService::ThumbnailService(QObject *parent)
    : QObject(parent)
    , m_memory(kMemoryEntries)
{
    m_pool.setMaxThreadCount(kThreads);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!appData.isEmpty()) {
        m_diskFolder = appData + QStringLiteral("/thumbnails");
        QThreadPool::globalInstance()->start([this] { pruneDiskCache(); });
    }
}

void ThumbnailService::setPlatform(const platform::IPlatform *platform)
{
    m_platform = platform;
}

QPixmap ThumbnailService::thumbnail(const QString &absolutePath, int side)
{
    if (absolutePath.isEmpty() || side <= 0)
        return {};
    const QString key = absolutePath + QLatin1Char('|') + QString::number(side);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (Entry *entry = m_memory.object(key)) {
        if (now - entry->checkedAt < kRecheckMs)
            return entry->pixmap;
        const QFileInfo info(absolutePath);
        if (info.exists() && stampOf(info) == entry->stamp) {
            entry->checkedAt = now;
            return entry->pixmap;
        }
        m_memory.remove(key);
    }
    if (m_pending.contains(key)) {
        m_queue.removeOne(key);
        m_queue.append(key);
        return {};
    }
    const QFileInfo info(absolutePath);
    if (!info.isFile()) {
        m_memory.insert(key, new Entry{QPixmap(), 0, now});
        return {};
    }
    m_pending.insert(key, Request{key, absolutePath, side, stampOf(info)});
    m_queue.append(key);
    while (m_queue.size() > kMaxQueued)
        m_pending.remove(m_queue.takeFirst());
    startNext();
    return {};
}

void ThumbnailService::startNext()
{
    while (m_running < kThreads && !m_queue.isEmpty()) {
        const Request request = m_pending.value(m_queue.takeLast());
        ++m_running;
        const QString diskFile = m_diskFolder.isEmpty()
            ? QString()
            : m_diskFolder + QLatin1Char('/')
                + QString::fromLatin1(QCryptographicHash::hash((request.key + QLatin1Char('|') + QString::number(request.stamp)).toUtf8(),
                                                               QCryptographicHash::Sha1).toHex())
                + QStringLiteral(".png");
        auto *watcher = new QFutureWatcher<Made>(this);
        connect(watcher, &QFutureWatcher<Made>::finished, this, [this, watcher, request, diskFile] {
            --m_running;
            const Made made = watcher->result();
            watcher->deleteLater();
            if (!made.unrealKind.isEmpty())
                m_unrealKinds.insert(request.path, made.unrealKind);
            const QString attempt = request.key + QLatin1Char('|') + QString::number(request.stamp);
            if (made.image.isNull() && ModelThumbnailer::canDraw(request.path) && !m_modelsNotDrawn.contains(attempt)
                && QFileInfo(request.path).size() <= kMaxModelBytes) {
                ModelThumbnailer::instance().request(request.path, request.side, [this, request, diskFile, attempt](const QImage &drawn) {
                    if (drawn.isNull()) {
                        m_modelsNotDrawn.insert(attempt);
                    } else if (!diskFile.isEmpty()) {
                        QDir().mkpath(QFileInfo(diskFile).path());
                        drawn.save(diskFile, "PNG");
                    }
                    finishRequest(request, drawn);
                });
                startNext();
                return;
            }
            finishRequest(request, made.image);
            startNext();
        });
        watcher->setFuture(QtConcurrent::run(&m_pool, makeThumbnail, request.path, request.side, m_platform, diskFile));
    }
}

void ThumbnailService::finishRequest(const Request &request, const QImage &image)
{
    m_pending.remove(request.key);
    m_memory.insert(request.key, new Entry{image.isNull() ? QPixmap() : QPixmap::fromImage(image), request.stamp,
                                           QDateTime::currentMSecsSinceEpoch()});
    emit ready(request.path);
}

void ThumbnailService::pruneDiskCache() const
{
    QDir folder(m_diskFolder);
    QFileInfoList files = folder.entryInfoList({QStringLiteral("*.png")}, QDir::Files);
    qint64 total = 0;
    for (const QFileInfo &file : std::as_const(files))
        total += file.size();
    if (total <= kMaxDiskBytes)
        return;
    std::sort(files.begin(), files.end(),
              [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() < b.lastModified(); });
    for (const QFileInfo &file : std::as_const(files)) {
        if (total <= kMaxDiskBytes)
            break;
        total -= file.size();
        QFile::remove(file.absoluteFilePath());
    }
}

} // namespace gitease::ui
