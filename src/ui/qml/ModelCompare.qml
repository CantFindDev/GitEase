// Two 3D models compared: the old one and the new one side by side, turned, moved and zoomed
// together, so the same side of both is always on screen. Every word and colour comes from C++
// (ui/widgets/ModelCompareView), which reads them from the wording and theme files (docs/09).
import QtQuick
import QtQuick.Layouts
import QtQuick3D
import QtQuick3D.AssetUtils

Item {
    id: root

    // ---- set from C++ ----
    property url beforeSource
    property url afterSource
    property string beforeTitle
    property string afterTitle
    property string beforeMessage
    property string afterMessage
    property color backgroundColor
    property color textColor
    property color mutedColor
    property bool wireframe: false
    property int gap: 12     // the theme's spacing, so the two sides sit apart like everything else
    property int margin: 8

    // One loader finished: whether the model opened, and what went wrong if not.
    signal sideLoaded(bool after, bool ok, string error)

    // ---- the one camera both sides share ----
    readonly property real defaultYaw: 35
    readonly property real defaultPitch: -20
    property real yaw: defaultYaw
    property real pitch: defaultPitch
    property real zoom: 1
    property vector3d panOffset: Qt.vector3d(0, 0, 0)
    // Both models inside one sphere, so a part that moved between versions is seen to move.
    property vector3d center: Qt.vector3d(0, 0, 0)
    property real radius: 1
    readonly property real fieldOfView: 45
    readonly property real distance: radius / Math.sin(fieldOfView * Math.PI / 360) * 1.15 / zoom

    focus: true

    // The box around one side's model, measured in C++ (ModelMeasure): Qt 6.8's loader cannot say.
    function setExtent(after, lo, hi) {
        (after ? afterView : beforeView).extent = {lo: lo, hi: hi}
        refit()
    }

    // Shows both models whole again, from the angle they were first shown at.
    function fit() {
        yaw = defaultYaw
        pitch = defaultPitch
        zoom = 1
        panOffset = Qt.vector3d(0, 0, 0)
        refit()
    }

    // Recomputes the sphere around both sides' boxes, as far as they are known.
    function refit() {
        var lo = null
        var hi = null
        for (const view of [beforeView, afterView]) {
            if (!view.visible || !view.extent)
                continue
            const b = view.extent
            lo = lo ? Qt.vector3d(Math.min(lo.x, b.lo.x), Math.min(lo.y, b.lo.y), Math.min(lo.z, b.lo.z)) : b.lo
            hi = hi ? Qt.vector3d(Math.max(hi.x, b.hi.x), Math.max(hi.y, b.hi.y), Math.max(hi.z, b.hi.z)) : b.hi
        }
        if (!lo)
            return
        center = lo.plus(hi).times(0.5)
        radius = Math.max(hi.minus(lo).length() / 2, 0.0001)
    }

    // Moves the shared pivot across the screen by a drag of (dx, dy) pixels.
    function pan(dx, dy, viewHeight) {
        const pivotSource = afterView.visible ? afterView : beforeView
        const perPixel = 2 * distance * Math.tan(fieldOfView * Math.PI / 360) / Math.max(viewHeight, 1)
        panOffset = panOffset.plus(pivotSource.pivotRight.times(-dx * perPixel)).plus(pivotSource.pivotUp.times(dy * perPixel))
    }

    // Turns both models: sideways without limit, up and down short of turning them over.
    function orbit(dYaw, dPitch) {
        yaw -= dYaw
        pitch = Math.max(-89, Math.min(89, pitch - dPitch))
    }

    // Moves the camera nearer or further by `factor`.
    function zoomBy(factor) {
        zoom = Math.max(0.05, Math.min(50, zoom * factor))
    }

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Left: orbit(10, 0); break
        case Qt.Key_Right: orbit(-10, 0); break
        case Qt.Key_Up: orbit(0, 10); break
        case Qt.Key_Down: orbit(0, -10); break
        case Qt.Key_Plus: case Qt.Key_Equal: zoomBy(1.2); break
        case Qt.Key_Minus: zoomBy(1 / 1.2); break
        case Qt.Key_Home: case Qt.Key_0: fit(); break
        default: return
        }
        event.accepted = true
    }

    // One side: a scene of its own with a camera that follows the shared numbers.
    component SideView: Item {
        id: side
        property url source
        property string title
        property string message
        property bool isAfter: false
        property var extent: null // {lo, hi}, set through root.setExtent
        readonly property alias pivotRight: pivot.right
        readonly property alias pivotUp: pivot.up

        visible: source.toString() !== ""
        Layout.fillWidth: true
        Layout.fillHeight: true
        onSourceChanged: extent = null

        View3D {
            anchors.fill: parent
            camera: camera
            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Color
                clearColor: root.backgroundColor
                antialiasingMode: SceneEnvironment.MSAA
                antialiasingQuality: SceneEnvironment.High
                debugSettings: DebugSettings { wireframeEnabled: root.wireframe }
            }

            Node {
                id: pivot
                position: root.center.plus(root.panOffset)
                eulerRotation: Qt.vector3d(root.pitch, root.yaw, 0)

                PerspectiveCamera {
                    id: camera
                    position: Qt.vector3d(0, 0, root.distance)
                    fieldOfView: root.fieldOfView
                    clipNear: Math.max(root.distance - root.radius * 4, root.distance / 1000)
                    clipFar: root.distance + root.radius * 4

                    // Light from just over the viewer's shoulder, so the side facing you is lit.
                    DirectionalLight {
                        eulerRotation: Qt.vector3d(-25, -20, 0)
                        brightness: 0.75
                    }
                }
            }
            // A softer light from above and one from below, so no side of the model is black.
            DirectionalLight {
                eulerRotation: Qt.vector3d(-70, 30, 0)
                brightness: 0.35
            }
            DirectionalLight {
                eulerRotation: Qt.vector3d(60, -150, 0)
                brightness: 0.2
            }

            RuntimeLoader {
                id: loader
                source: side.source
                onStatusChanged: {
                    if (status === RuntimeLoader.Success)
                        root.sideLoaded(side.isAfter, true, "")
                    else if (status === RuntimeLoader.Error)
                        root.sideLoaded(side.isAfter, false, errorString)
                }
            }
        }

        Text {
            anchors { left: parent.left; top: parent.top; right: parent.right; margins: root.margin }
            text: side.title
            color: root.textColor
            font.bold: true
            elide: Text.ElideRight
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 4 * root.margin
            visible: side.message !== ""
            text: side.message
            color: root.mutedColor
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: root.gap

        SideView {
            id: beforeView
            source: root.beforeSource
            title: root.beforeTitle
            message: root.beforeMessage
        }
        SideView {
            id: afterView
            source: root.afterSource
            title: root.afterTitle
            message: root.afterMessage
            isAfter: true
        }
    }

    // Left drag turns, right or middle drag moves, the wheel zooms, a double click fits again.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        property point last
        onPressed: (mouse) => { last = Qt.point(mouse.x, mouse.y); root.forceActiveFocus() }
        onPositionChanged: (mouse) => {
            const dx = mouse.x - last.x
            const dy = mouse.y - last.y
            last = Qt.point(mouse.x, mouse.y)
            if (mouse.buttons & Qt.LeftButton)
                root.orbit(dx * 0.4, dy * 0.4)
            else
                root.pan(dx, dy, height)
        }
        onDoubleClicked: root.fit()
        onWheel: (wheel) => root.zoomBy(Math.pow(1.0015, wheel.angleDelta.y))
    }
}
