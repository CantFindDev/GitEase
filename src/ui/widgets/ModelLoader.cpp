#include "ui/widgets/ModelLoader.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"

#include <QHash>
#include <QMatrix4x4>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSet>

// Private Qt Quick 3D and Timeline, as RuntimeLoader itself uses them (Qt 6.8.3, pinned).
#include <QtQuick3D/private/qquick3dmodel_p.h>
#include <QtQuick3D/private/qquick3dskin_p.h>
#include <QtQuick3DAssetImport/private/qssgassetimportmanager_p.h>
#include <QtQuick3DAssetUtils/private/qssgqmlutilities_p.h>
#include <QtQuick3DAssetUtils/private/qssgrtutilities_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedesc_p.h>
#include <QtQuick3DRuntimeRender/private/qssgrenderbuffermanager_p.h>
#include <QtQuickTimeline/private/qquicktimeline_p.h>
#include <QtQuickTimeline/private/qquicktimelineanimation_p.h>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

// The name a channel animates, as Qt's own timelines call it.
QByteArray propertyName(QSSGSceneDesc::Animation::Channel::TargetProperty property)
{
    using Target = QSSGSceneDesc::Animation::Channel::TargetProperty;
    switch (property) {
    case Target::Position: return QByteArrayLiteral("position");
    case Target::Rotation: return QByteArrayLiteral("rotation");
    case Target::Scale: return QByteArrayLiteral("scale");
    case Target::Weight: return QByteArrayLiteral("weight");
    case Target::Unknown: break;
    }
    return {};
}

// Whether `matrix` is the identity, give or take what float arithmetic leaves behind.
bool nearlyIdentity(const QMatrix4x4 &matrix)
{
    // The last column holds positions in the file's units, which can be in the thousands.
    const float scale = std::max(1.0f, matrix.column(3).toVector3D().length());
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const float expected = row == column ? 1.0f : 0.0f;
            const float tolerance = column == 3 && row < 3 ? 1e-3f * scale : 1e-3f;
            if (std::abs(matrix(row, column) - expected) > tolerance)
                return false;
        }
    }
    return true;
}

// The skin's bones, in the order its inverse bind poses are listed.
QList<QQuick3DNode *> jointsOf(QQuick3DSkin &skin)
{
    QQmlListProperty<QQuick3DNode> list = skin.joints();
    QList<QQuick3DNode *> joints;
    const qsizetype count = list.count ? list.count(&list) : 0;
    for (qsizetype i = 0; i < count; ++i)
        joints.append(list.at(&list, i));
    return joints;
}

// Qt draws a skinned model only by its bones and ignores the model's own placement, which glTF
// files expect. assimp's FBX bones (and some other formats') leave that placement out of the
// bind poses instead, so the model comes out unplaced: at the origin, turned, and in an FBX
// often a hundredth of its size. Folding the model's placement into the bind poses puts it where
// the file has it; a skin that already places the model is left alone.
void placeSkinnedModels(QQuick3DNode &root, bool fbx)
{
    const QMatrix4x4 rootInverse = root.sceneTransform().inverted();
    QSet<QQuick3DSkin *> done;
    for (QQuick3DModel *model : root.findChildren<QQuick3DModel *>()) {
        QQuick3DSkin *skin = model->skin();
        if (!skin || done.contains(skin))
            continue;
        done.insert(skin);
        const QList<QQuick3DNode *> joints = jointsOf(*skin);
        QList<QMatrix4x4> poses = skin->inverseBindPoses();
        if (joints.isEmpty() || poses.size() < joints.size())
            continue;
        const QMatrix4x4 placement = rootInverse * model->sceneTransform();
        if (nearlyIdentity(placement))
            continue;
        // Unplaced means every bone in its rest pose cancels its own bind pose.
        bool unplaced = true;
        for (qsizetype i = 0; i < joints.size() && unplaced; ++i)
            unplaced = joints[i] && nearlyIdentity(rootInverse * joints[i]->sceneTransform() * poses.at(i));
        if (!fbx && !unplaced)
            continue;
        for (QMatrix4x4 &pose : poses)
            pose = pose * placement;
        skin->setInverseBindPoses(poses);
    }
}

} // namespace

ModelLoader::ModelLoader(QQuick3DNode *parent)
    : QQuick3DNode(parent)
{
}

void ModelLoader::registerTypes()
{
    static bool registered = false;
    if (registered)
        return;
    registered = true;
    qmlRegisterType<ModelLoader>("GitEase.Models", 1, 0, "ModelLoader");
    qmlRegisterType<BoneShapes>("GitEase.Models", 1, 0, "BoneShapes");
}

void ModelLoader::setSource(const QUrl &source)
{
    const QQmlContext *context = qmlContext(this);
    const QUrl resolved = context ? context->resolvedUrl(source) : source;
    if (m_source == resolved)
        return;
    m_source = resolved;
    emit sourceChanged();
    if (isComponentComplete())
        load();
}

void ModelLoader::componentComplete()
{
    QQuick3DNode::componentComplete();
    load();
}

QStringList ModelLoader::animations() const
{
    QStringList names;
    for (const Clip &clip : m_clips)
        names << clip.name;
    return names;
}

void ModelLoader::load()
{
    delete m_root;
    m_root.clear();
    QSSGBufferManager::unregisterMeshData(m_assetId);
    m_assetId.clear();
    m_clips.clear();
    m_rest.clear();
    m_bones.clear();
    m_materials.clear();
    m_current = -1;
    m_status = Status::Empty;
    m_error.clear();

    if (m_source.isValid() && !m_source.isEmpty()) {
        QSSGAssetImportManager importer;
        QSSGSceneDesc::Scene scene;
        QString error;
        if (importer.importFile(m_source, scene, &error) != QSSGAssetImportManager::ImportState::Success || !scene.root) {
            m_status = Status::Error;
            m_error = error;
            // Scene::cleanup reads the root without checking it (Qt 6.8.3): a scene without one crashes.
            if (scene.root)
                scene.cleanup();
        } else {
            m_status = Status::Success;
            // The animations are made after the rest pose is read, and never start by themselves.
            const QSSGSceneDesc::Scene::Animations animations = scene.animations;
            scene.animations.clear();
            m_root = new QQuick3DNode(this);
            QSSGRuntimeUtils::createScene(*m_root, scene);
            m_assetId = scene.id;
            // Qt leaves the materials nameless; their names in the file find the project's own
            // materials for them (a Unity .mat of the same name).
            for (QSSGSceneDesc::Node *resource : scene.resources) {
                if (resource && resource->nodeType == QSSGSceneDesc::Node::Type::Material && resource->obj && !resource->name.isEmpty()) {
                    resource->obj->setObjectName(QString::fromUtf8(resource->name));
                    if (!m_materials.contains(resource->obj->objectName()))
                        m_materials.append(resource->obj->objectName());
                }
            }

            placeSkinnedModels(*m_root, m_source.path().endsWith(QStringLiteral(".fbx"), Qt::CaseInsensitive));

            QSet<QQuick3DNode *> bones;
            for (QQuick3DModel *model : m_root->findChildren<QQuick3DModel *>()) {
                if (QQuick3DSkin *skin = model->skin()) {
                    for (QQuick3DNode *joint : jointsOf(*skin)) {
                        if (joint && !bones.contains(joint)) {
                            bones.insert(joint);
                            m_bones.append({joint, -1});
                        }
                    }
                }
            }
            for (Bone &bone : m_bones) {
                for (QQuick3DNode *above = bone.node->parentNode(); above && above != m_root; above = above->parentNode()) {
                    if (bones.contains(above)) {
                        bone.parent = int(std::find_if(m_bones.cbegin(), m_bones.cend(),
                                                       [above](const Bone &b) { return b.node == above; })
                                          - m_bones.cbegin());
                        break;
                    }
                }
            }

            QSet<QPair<QObject *, QByteArray>> kept;
            for (const QSSGSceneDesc::Animation *animation : animations) {
                for (const QSSGSceneDesc::Animation::Channel *channel : animation->channels) {
                    QObject *target = channel->target ? channel->target->obj : nullptr;
                    const QByteArray property = propertyName(channel->targetProperty);
                    if (!target || property.isEmpty() || kept.contains({target, property}))
                        continue;
                    kept.insert({target, property});
                    m_rest.append({target, property, target->property(property.constData())});
                }
            }
            QObject *timelineParent = scene.root->obj;
            for (const QSSGSceneDesc::Animation *animation : animations) {
                if (animation->channels.isEmpty() || !timelineParent)
                    continue;
                const QList<QQuickTimeline *> before = timelineParent->findChildren<QQuickTimeline *>(Qt::FindDirectChildrenOnly);
                QSSGQmlUtilities::createTimelineAnimation(*animation, timelineParent, false);
                for (QQuickTimeline *timeline : timelineParent->findChildren<QQuickTimeline *>(Qt::FindDirectChildrenOnly)) {
                    if (before.contains(timeline))
                        continue;
                    // Qt starts every animation it makes; GitEase plays them from its own clock.
                    for (QQuickTimelineAnimation *player : timeline->findChildren<QQuickTimelineAnimation *>())
                        player->setRunning(false);
                    QString name = QString::fromUtf8(animation->name);
                    if (name.isEmpty()) {
                        name = core::L(QStringLiteral("modelCompare.unnamedAnimation"),
                                       {{QStringLiteral("number"), QString::number(m_clips.size() + 1)}});
                    }
                    m_clips.append({name, qreal(animation->length), timeline});
                }
            }
            scene.animations = animations;
            scene.cleanup();
            restorePose();
        }
    }
    if (m_status == Status::Error)
        qCInfo(core::logUi).noquote() << "3D model could not be opened:" << m_error;

    emit statusChanged();
    // The animation asked for stays asked for when the file is swapped for another version of it.
    pose();
    emit animationChanged();
}

void ModelLoader::setAnimation(const QString &name)
{
    if (m_wanted == name)
        return;
    m_wanted = name;
    pose();
    emit animationChanged();
}

void ModelLoader::pose()
{
    int index = -1;
    for (int i = 0; i < m_clips.size(); ++i) {
        if (m_clips[i].name == m_wanted) {
            index = i;
            break;
        }
    }
    if (m_current >= 0 && m_current != index && m_clips[m_current].timeline)
        m_clips[m_current].timeline->setEnabled(false);
    // Parts the new animation doesn't move would otherwise keep the old one's pose.
    if (m_current != index)
        restorePose();
    m_current = index;
    applyPose();
    emit posed();
}

void ModelLoader::setTime(qreal ms)
{
    if (qFuzzyCompare(m_time + 1, ms + 1))
        return;
    m_time = ms;
    applyPose();
    emit timeChanged();
    emit posed();
}

QList<QVector3D> ModelLoader::boneLines() const
{
    QList<QVector3D> lines;
    const QMatrix4x4 own = sceneTransform().inverted();
    QList<QVector3D> where;
    where.reserve(m_bones.size());
    for (const Bone &bone : m_bones)
        where.append(bone.node ? own.map(bone.node->scenePosition()) : QVector3D());
    for (int i = 0; i < m_bones.size(); ++i) {
        if (m_bones[i].parent >= 0 && m_bones[i].node && m_bones[m_bones[i].parent].node)
            lines << where[m_bones[i].parent] << where[i];
    }
    return lines;
}

void ModelLoader::restorePose()
{
    for (const Rest &rest : std::as_const(m_rest)) {
        if (rest.target)
            rest.target->setProperty(rest.property.constData(), rest.value);
    }
}

void ModelLoader::applyPose()
{
    if (m_current < 0)
        return;
    QQuickTimeline *timeline = m_clips[m_current].timeline;
    if (!timeline)
        return;
    timeline->setEnabled(true);
    const qreal frame = std::clamp(m_time, 0.0, m_clips[m_current].length);
    // The timeline skips a frame it already shows, though enabling it, or restoring the rest pose,
    // may have moved the model since; stepping off it first makes it pose again.
    timeline->setCurrentFrame(frame + 1);
    timeline->setCurrentFrame(frame);
}

BoneShapes::BoneShapes(QQuick3DObject *parent)
    : QQuick3DGeometry(parent)
{
    setPrimitiveType(PrimitiveType::Triangles);
    addAttribute(Attribute::PositionSemantic, 0, Attribute::F32Type);
    addAttribute(Attribute::NormalSemantic, sizeof(float) * 3, Attribute::F32Type);
    setStride(sizeof(float) * 6);
}

void BoneShapes::setLoader(ModelLoader *loader)
{
    if (m_loader == loader)
        return;
    if (m_loader)
        disconnect(m_loader, nullptr, this, nullptr);
    m_loader = loader;
    if (m_loader)
        connect(m_loader, &ModelLoader::posed, this, &BoneShapes::rebuild);
    rebuild();
    emit loaderChanged();
}

void BoneShapes::rebuild()
{
    // Each bone is two four-sided pyramids joined at a ring a fifth of the way along: broad near
    // the joint it turns about, pointed at the next one. Every face has its own normal, so the
    // light shows its facets.
    const QList<QVector3D> lines = m_loader ? m_loader->boneLines() : QList<QVector3D>();
    QList<float> data;
    data.reserve(lines.size() / 2 * 8 * 3 * 6);
    QVector3D lo;
    QVector3D hi;
    bool first = true;
    const auto face = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) {
        const QVector3D normal = QVector3D::normal(a, b, c);
        for (const QVector3D &point : {a, b, c}) {
            data << point.x() << point.y() << point.z() << normal.x() << normal.y() << normal.z();
            lo = first ? point : QVector3D(std::min(lo.x(), point.x()), std::min(lo.y(), point.y()), std::min(lo.z(), point.z()));
            hi = first ? point : QVector3D(std::max(hi.x(), point.x()), std::max(hi.y(), point.y()), std::max(hi.z(), point.z()));
            first = false;
        }
    };
    for (qsizetype i = 0; i + 1 < lines.size(); i += 2) {
        const QVector3D from = lines[i];
        const QVector3D to = lines[i + 1];
        const QVector3D along = to - from;
        const float length = along.length();
        if (length <= 0)
            continue;
        const QVector3D axis = along / length;
        // Any two directions square to the bone and to each other.
        const QVector3D helper = std::abs(axis.y()) < 0.9f ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0);
        const QVector3D side = QVector3D::crossProduct(axis, helper).normalized();
        const QVector3D up = QVector3D::crossProduct(side, axis);
        const QVector3D middle = from + along * 0.2f;
        const float width = length * 0.1f;
        const QVector3D ring[4] = {middle + side * width, middle + up * width, middle - side * width, middle - up * width};
        for (int k = 0; k < 4; ++k) {
            const QVector3D &a = ring[k];
            const QVector3D &b = ring[(k + 1) % 4];
            face(from, b, a);
            face(to, a, b);
        }
    }
    setVertexData(QByteArray(reinterpret_cast<const char *>(data.constData()), data.size() * qsizetype(sizeof(float))));
    setBounds(lo, hi);
    update();
}

} // namespace gitease::ui
