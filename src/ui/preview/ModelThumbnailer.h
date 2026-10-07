#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>

class QQmlEngine;
class QQuickItem;
class QQuickRenderControl;
class QQuickWindow;
class QRhiRenderBuffer;
class QRhiRenderPassDescriptor;
class QRhiTexture;
class QRhiTextureRenderTarget;

namespace gitease::ui {

/// Draws 3D models into pictures off screen, from the 3D viewer's angle and with its lights, one at a
/// time on the GUI thread: Qt Quick 3D's importer is not thread-safe. Each model is imported twice
/// (drawn, then measured to frame it), so callers keep the files they send small.
class ModelThumbnailer final : public QObject {
    Q_OBJECT
public:
    /// The one drawer every thumbnail shares.
    static ModelThumbnailer &instance();
    ~ModelThumbnailer() override;

    /// Whether the importer reads files like `path` (FBX, OBJ, glTF, Collada, STL, PLY, 3DS).
    static bool canDraw(const QString &path);

    /// Queues `absolutePath` to be drawn `side` pixels square; `done` gets the picture on a
    /// see-through background, or a null image when the model could not be opened or drawn.
    void request(const QString &absolutePath, int side, std::function<void(const QImage &)> done);

private:
    explicit ModelThumbnailer(QObject *parent = nullptr);

    /// One model waiting to be drawn, and everyone waiting for it.
    struct Job {
        QString path;
        int side = 0;
        QList<std::function<void(const QImage &)>> done;
    };

    /// Sets up the off-screen window and its render target once; false when this machine cannot.
    bool ensureRenderer();
    /// Draws one frame; with `read`, returns what it drew.
    QImage renderFrame(bool read);
    /// Starts the next queued model after a short pause, so the window stays responsive between them.
    void scheduleNext();
    void startNext();
    /// One tick while a model loads: draws a frame and finishes once the loader is done or gave up.
    void step();
    /// Hands `image` to everyone waiting for the current model and moves on.
    void finish(const QImage &image);

    QList<Job> m_queue;
    std::unique_ptr<Job> m_current;
    QElapsedTimer m_clock;
    QTimer m_tick;
    bool m_broken = false; ///< the renderer could not be set up; every request gets a null image

    std::unique_ptr<QQuickRenderControl> m_control;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQmlEngine> m_engine;
    QQuickItem *m_scene = nullptr; ///< owned by m_window's content item
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiRenderBuffer> m_depth;
    std::unique_ptr<QRhiTextureRenderTarget> m_target;
    std::unique_ptr<QRhiRenderPassDescriptor> m_pass;
};

} // namespace gitease::ui
