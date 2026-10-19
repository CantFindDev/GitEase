#include "ui/preview/ModelThumbnailer.h"

#include "core/log/Log.h"
#include "core/preview/FileKinds.h"
#include "ui/widgets/ModelLoader.h"
#include "ui/widgets/ModelMeasure.h"

#include <QCoreApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QUrl>
#include <QVariant>
#include <QVector3D>
#include <rhi/qrhi.h>

namespace gitease::ui {
namespace {

/// The size every model is drawn at before it is scaled to what was asked for.
constexpr int kDrawSide = 512;
/// How often a loading model gets a frame, in ms; the loader only moves on while frames are drawn.
constexpr int kTickMs = 16;
/// How long a model may take to open before it is given up on.
constexpr qint64 kGiveUpMs = 20000;
/// The pause between two models, so the window answers clicks in between.
constexpr int kBetweenModelsMs = 60;

} // namespace

ModelThumbnailer &ModelThumbnailer::instance()
{
    static ModelThumbnailer *thumbnailer = new ModelThumbnailer(qApp);
    return *thumbnailer;
}

ModelThumbnailer::ModelThumbnailer(QObject *parent)
    : QObject(parent)
{
    m_tick.setInterval(kTickMs);
    connect(&m_tick, &QTimer::timeout, this, &ModelThumbnailer::step);
}

ModelThumbnailer::~ModelThumbnailer()
{
    m_target.reset();
    m_pass.reset();
    m_depth.reset();
    m_texture.reset();
    if (m_window && m_scene)
        delete m_scene;
    m_window.reset();
    m_control.reset();
}

bool ModelThumbnailer::canDraw(const QString &path)
{
    static const QStringList endings{QStringLiteral("fbx"), QStringLiteral("obj"), QStringLiteral("gltf"),
                                     QStringLiteral("glb"), QStringLiteral("dae"), QStringLiteral("stl"),
                                     QStringLiteral("ply"), QStringLiteral("3ds")};
    return endings.contains(core::fileEnding(path));
}

void ModelThumbnailer::request(const QString &absolutePath, int side, std::function<void(const QImage &)> done)
{
    if (m_current && m_current->path == absolutePath && m_current->side == side) {
        m_current->done.append(std::move(done));
        return;
    }
    for (Job &job : m_queue) {
        if (job.path == absolutePath && job.side == side) {
            job.done.append(std::move(done));
            return;
        }
    }
    m_queue.append(Job{absolutePath, side, {std::move(done)}});
    if (!m_current)
        scheduleNext();
}

bool ModelThumbnailer::ensureRenderer()
{
    if (m_scene)
        return true;
    if (m_broken)
        return false;
    m_broken = true;
    const QSize size(kDrawSide, kDrawSide);
    m_control = std::make_unique<QQuickRenderControl>();
    m_window = std::make_unique<QQuickWindow>(m_control.get());
    m_window->resize(size);
    m_window->setColor(Qt::transparent);
    if (!m_control->initialize()) {
        qCWarning(core::logUi) << "3D thumbnails: the off-screen renderer could not start";
        return false;
    }
    QRhi *rhi = m_control->rhi();
    m_texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    m_depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    if (!m_texture->create() || !m_depth->create())
        return false;
    QRhiTextureRenderTargetDescription description{QRhiColorAttachment(m_texture.get())};
    description.setDepthStencilBuffer(m_depth.get());
    m_target.reset(rhi->newTextureRenderTarget(description));
    m_pass.reset(m_target->newCompatibleRenderPassDescriptor());
    m_target->setRenderPassDescriptor(m_pass.get());
    if (!m_target->create())
        return false;
    m_window->setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(m_target.get()));

    ModelLoader::registerTypes();
    m_engine = std::make_unique<QQmlEngine>();
    QQmlComponent component(m_engine.get(), QUrl(QStringLiteral("qrc:/gitease/ModelThumbnail.qml")));
    m_scene = qobject_cast<QQuickItem *>(component.create());
    if (!m_scene) {
        qCWarning(core::logUi).noquote() << "3D thumbnails: the scene did not load:" << component.errorString();
        return false;
    }
    m_scene->setParentItem(m_window->contentItem());
    m_scene->setSize(QSizeF(size));
    m_broken = false;
    return true;
}

QImage ModelThumbnailer::renderFrame(bool read)
{
    QRhiReadbackResult readback;
    m_control->polishItems();
    m_control->beginFrame();
    m_control->sync();
    m_control->render();
    if (read) {
        QRhiResourceUpdateBatch *batch = m_control->rhi()->nextResourceUpdateBatch();
        batch->readBackTexture(m_texture.get(), &readback);
        m_control->commandBuffer()->resourceUpdate(batch);
    }
    m_control->endFrame();
    if (!read || readback.data.isEmpty())
        return {};
    QImage image(reinterpret_cast<const uchar *>(readback.data.constData()), readback.pixelSize.width(),
                 readback.pixelSize.height(), QImage::Format_RGBA8888_Premultiplied);
    return m_control->rhi()->isYUpInFramebuffer() ? image.mirrored() : image.copy();
}

void ModelThumbnailer::scheduleNext()
{
    QTimer::singleShot(kBetweenModelsMs, this, &ModelThumbnailer::startNext);
}

void ModelThumbnailer::startNext()
{
    if (m_current || m_queue.isEmpty())
        return;
    m_current = std::make_unique<Job>(m_queue.takeLast());
    if (!ensureRenderer()) {
        finish({});
        return;
    }
    m_scene->setProperty("source", QUrl::fromLocalFile(m_current->path));
    m_clock.start();
    m_tick.start();
}

void ModelThumbnailer::step()
{
    renderFrame(false);
    const int state = m_scene->property("loadState").toInt();
    if (state == 0 && m_clock.elapsed() < kGiveUpMs)
        return;
    m_tick.stop();
    if (state != 1) {
        qCInfo(core::logUi) << "3D thumbnail: the model did not open";
        finish({});
        return;
    }
    const ModelFacts facts = measureModel(m_current->path);
    if (!facts.ok) {
        finish({});
        return;
    }
    QMetaObject::invokeMethod(m_scene, "setExtent", Q_ARG(QVariant, QVariant::fromValue(facts.minimum)),
                              Q_ARG(QVariant, QVariant::fromValue(facts.maximum)));
    renderFrame(false);
    const QImage drawn = renderFrame(true);
    const int side = m_current->side;
    finish(drawn.isNull() ? QImage() : drawn.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void ModelThumbnailer::finish(const QImage &image)
{
    if (m_scene) {
        m_scene->setProperty("source", QUrl());
        renderFrame(false);
    }
    const std::unique_ptr<Job> job = std::move(m_current);
    for (const auto &done : job->done)
        done(image);
    scheduleNext();
}

} // namespace gitease::ui
