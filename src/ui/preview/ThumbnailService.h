#pragma once

#include <QCache>
#include <QObject>
#include <QPixmap>
#include <QThreadPool>

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

/// Small pictures of files for rows and cards (docs/ui/06 §5), made off the UI thread. Tried in
/// order: the preview a Photoshop, Blender or Unreal file carries, anything Qt can read (decoded at the
/// size asked for), the operating system's own thumbnail; a file with none gets its kind icon
/// from the caller. Kept in memory and on disk; never an error, and never a download.
class ThumbnailService final : public QObject {
    Q_OBJECT
public:
    /// The one service every view shares.
    static ThumbnailService &instance();

    /// The platform whose thumbnails are tried last; set once at start-up, may stay unset.
    void setPlatform(const platform::IPlatform *platform);

    /// The thumbnail of the file at `absolutePath`, `side` device pixels across, if it is ready.
    /// Otherwise a null pixmap: it is being made, and ready() follows, or there is none to make.
    QPixmap thumbnail(const QString &absolutePath, int side);

signals:
    /// A thumbnail for `absolutePath` was made, or found impossible; ask again to get it.
    void ready(const QString &absolutePath);

private:
    explicit ThumbnailService(QObject *parent = nullptr);

    /// One thumbnail asked for and not made yet.
    struct Request {
        QString key;
        QString path;
        int side = 0;
        qint64 stamp = 0;
    };
    /// A made thumbnail, or a null one for a file that has none, with the file's stamp it was made from.
    struct Entry {
        QPixmap pixmap;
        qint64 stamp = 0;
        qint64 checkedAt = 0; ///< when the stamp was last compared with the file, in ms
    };

    /// Starts queued requests, newest first, while fewer than the pool's threads are busy.
    void startNext();
    /// Deletes the oldest disk thumbnails until the folder is under its limit.
    void pruneDiskCache() const;

    QCache<QString, Entry> m_memory;
    QHash<QString, Request> m_pending; ///< by key, queued or running
    QList<QString> m_queue;            ///< keys in the order they were asked for
    int m_running = 0;
    QThreadPool m_pool;
    const platform::IPlatform *m_platform = nullptr;
    QString m_diskFolder;
};

} // namespace gitease::ui
