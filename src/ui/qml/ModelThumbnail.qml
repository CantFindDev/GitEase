// One 3D model drawn for a thumbnail (ui/preview/ModelThumbnailer), off screen, from the same angle
// and with the same lights as the 3D viewer, on a see-through background.
import QtQuick
import QtQuick3D
import GitEase.Models

Item {
    id: root

    property url source
    // ModelLoader's status, read by C++ every frame: 0 empty, 1 success, 2 error.
    readonly property int loadState: loader.status === ModelLoader.Success ? 1
                                   : loader.status === ModelLoader.Error ? 2 : 0
    property vector3d center: Qt.vector3d(0, 0, 0)
    property real radius: 1
    readonly property real fieldOfView: 40
    readonly property real distance: radius / Math.sin(fieldOfView * Math.PI / 360) * 1.05

    // Frames the box from `lo` to `hi`, measured in C++ (ModelMeasure).
    function setExtent(lo, hi) {
        center = lo.plus(hi).times(0.5)
        radius = Math.max(hi.minus(lo).length() / 2, 0.0001)
    }

    View3D {
        anchors.fill: parent
        camera: camera
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            antialiasingMode: SceneEnvironment.MSAA
            antialiasingQuality: SceneEnvironment.VeryHigh
        }

        Node {
            position: root.center
            eulerRotation: Qt.vector3d(-20, 35, 0)

            PerspectiveCamera {
                id: camera
                position: Qt.vector3d(0, 0, root.distance)
                fieldOfView: root.fieldOfView
                clipNear: Math.max(root.distance - root.radius * 4, root.distance / 1000)
                clipFar: root.distance + root.radius * 4

                DirectionalLight {
                    eulerRotation: Qt.vector3d(-25, -20, 0)
                    brightness: 0.75
                }
            }
        }
        DirectionalLight {
            eulerRotation: Qt.vector3d(-70, 30, 0)
            brightness: 0.35
        }
        DirectionalLight {
            eulerRotation: Qt.vector3d(60, -150, 0)
            brightness: 0.2
        }

        // In its rest pose: a thumbnail never plays an animation.
        ModelLoader {
            id: loader
            source: root.source
        }
    }
}
