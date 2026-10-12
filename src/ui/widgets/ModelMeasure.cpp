#include "ui/widgets/ModelMeasure.h"
#include "core/log/Log.h"

#include <QMatrix4x4>
#include <QMutex>
#include <QQuaternion>
#include <QUrl>
#include <QVariant>

// Qt Quick 3D's own importer and the scene it hands back. Private API: GitEase pins Qt 6.8.3, so
// it cannot change underneath, and it is the only way to read a model exactly as the viewer does.
#include <QtQuick3DAssetImport/private/qssgassetimportmanager_p.h>
#include <QtQuick3DAssetUtils/private/qssgscenedesc_p.h>
#include <QtQuick3DUtils/private/qssgmesh_p.h>

#include <algorithm>

namespace gitease::ui {
namespace {

// A node's own placement: scale, then rotation, then position, the order Qt Quick 3D applies them in.
QMatrix4x4 localTransform(const QSSGSceneDesc::Node &node)
{
    QVector3D position;
    QQuaternion rotation;
    QVector3D scale(1, 1, 1);
    for (const QSSGSceneDesc::Property *property : node.properties) {
        if (property->name == "position" && property->value.canConvert<QVector3D>())
            position = property->value.value<QVector3D>();
        else if (property->name == "rotation" && property->value.canConvert<QQuaternion>())
            rotation = property->value.value<QQuaternion>();
        else if (property->name == "eulerRotation" && property->value.canConvert<QVector3D>())
            rotation = QQuaternion::fromEulerAngles(property->value.value<QVector3D>());
        else if (property->name == "scale" && property->value.canConvert<QVector3D>())
            scale = property->value.value<QVector3D>();
    }
    QMatrix4x4 matrix;
    matrix.translate(position);
    matrix.rotate(rotation);
    matrix.scale(scale);
    return matrix;
}

// The mesh a model node draws, or nothing: the importer stores it as a mesh pointer in "source"
// (or, through the general setter, as a plain node pointer).
const QSSGMesh::Mesh *meshOf(const QSSGSceneDesc::Node &node, const QSSGSceneDesc::Scene &scene)
{
    for (const QSSGSceneDesc::Property *property : node.properties) {
        if (property->name != "source")
            continue;
        const QSSGSceneDesc::Mesh *mesh = nullptr;
        if (property->value.metaType() == QMetaType::fromType<QSSGSceneDesc::Mesh *>()) {
            mesh = property->value.value<QSSGSceneDesc::Mesh *>();
        } else if (property->value.metaType() == QMetaType::fromType<QSSGSceneDesc::Node *>()) {
            const auto *target = property->value.value<QSSGSceneDesc::Node *>();
            if (target && target->nodeType == QSSGSceneDesc::Node::Type::Mesh)
                mesh = static_cast<const QSSGSceneDesc::Mesh *>(target);
        }
        if (!mesh)
            continue;
        if (mesh->idx >= 0 && mesh->idx < scene.meshStorage.size())
            return &scene.meshStorage.at(mesh->idx);
    }
    return nullptr;
}

// Adds every model under `node` to `facts`, placed by the transforms of all its parents.
void visit(const QSSGSceneDesc::Node &node, const QMatrix4x4 &parent, const QSSGSceneDesc::Scene &scene,
           ModelFacts &facts)
{
    const QMatrix4x4 global = parent * localTransform(node);
    if (node.nodeType == QSSGSceneDesc::Node::Type::Model) {
        if (const QSSGMesh::Mesh *mesh = meshOf(node, scene)) {
            const QSSGMesh::Mesh::VertexBuffer vertices = mesh->vertexBuffer();
            if (vertices.stride > 0)
                facts.vertices += vertices.data.size() / vertices.stride;
            for (const QSSGMesh::Mesh::Subset &subset : mesh->subsets()) {
                ++facts.parts;
                if (mesh->drawMode() == QSSGMesh::Mesh::DrawMode::Triangles)
                    facts.triangles += subset.count / 3;
                const QVector3D lo = subset.bounds.min;
                const QVector3D hi = subset.bounds.max;
                if (lo.x() > hi.x())
                    continue; // an empty part
                for (int corner = 0; corner < 8; ++corner) {
                    const QVector3D local((corner & 1) ? hi.x() : lo.x(), (corner & 2) ? hi.y() : lo.y(),
                                          (corner & 4) ? hi.z() : lo.z());
                    const QVector3D placed = global.map(local);
                    if (!facts.ok) {
                        facts.minimum = facts.maximum = placed;
                        facts.ok = true;
                    }
                    facts.minimum = QVector3D(std::min(facts.minimum.x(), placed.x()), std::min(facts.minimum.y(), placed.y()),
                                              std::min(facts.minimum.z(), placed.z()));
                    facts.maximum = QVector3D(std::max(facts.maximum.x(), placed.x()), std::max(facts.maximum.y(), placed.y()),
                                              std::max(facts.maximum.z(), placed.z()));
                }
            }
        }
    }
    for (const QSSGSceneDesc::Node *child : node.children) {
        if (child)
            visit(*child, global, scene, facts);
    }
}

} // namespace

ModelFacts measureModel(const QString &file)
{
    // The importer keeps shared state of its own; one import at a time, whoever asks.
    static QMutex importing;
    const QMutexLocker lock(&importing);
    ModelFacts facts;
    QSSGSceneDesc::Scene scene;
    QSSGAssetImportManager importer;
    QString error;
    if (importer.importFile(QUrl::fromLocalFile(file), scene, &error) != QSSGAssetImportManager::ImportState::Success
        || !scene.root) {
        qCInfo(core::logUi).noquote() << "3D model could not be measured:" << error;
        // Scene::cleanup reads the root without checking it (Qt 6.8.3): a scene without one crashes.
        if (scene.root)
            scene.cleanup();
        return facts;
    }
    visit(*scene.root, QMatrix4x4(), scene, facts);
    if (!facts.ok)
        qCInfo(core::logUi).noquote() << "3D model has nothing to measure:" << scene.meshStorage.size() << "meshes";
    scene.cleanup();
    return facts;
}

} // namespace gitease::ui
