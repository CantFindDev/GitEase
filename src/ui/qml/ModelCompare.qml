// Two 3D models compared: the old one and the new one side by side, turned, moved and zoomed
// together, so the same side of both is always on screen. Every word and colour comes from C++
// (ui/widgets/ModelCompareView), which reads them from the wording and theme files (docs/09).
import QtQuick
import QtQuick.Layouts
import QtQuick3D
import GitEase.Models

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
    // How surfaces are drawn: with their own materials or in plain clay, and lit or flat.
    property bool useMaterials: true
    property bool lit: true
    // A material shown on a sphere instead of a model (a Unity .mat): an object with baseColor,
    // baseMap, tiling, offset, normalMap, normalStrength, emission, emissionMap, metalness,
    // roughness, unlit and opacity, and for the Specular workflow specular, specularColor,
    // specularMap and glossiness; null for a model.
    property var beforeSphere: null
    property var afterSphere: null
    // The bones of a skinned model, drawn over it in boneColor.
    property bool showBones: false
    property color boneColor: "white"
    // The animation both sides are posed by (empty: their rest pose), where in it they are, in
    // milliseconds, and whether that moves on by itself. A side without that animation stands
    // still; a shorter one rests on its last frame until the longer one starts again.
    property string animationName: ""
    property real animationTime: 0
    property bool playing: false
    // Every animation either side has, the newer side's first, and the longer one's length.
    readonly property var animationNames: {
        const names = []
        for (const view of [afterView, beforeView]) {
            if (!view.visible)
                continue
            for (const name of view.animations)
                if (names.indexOf(name) < 0)
                    names.push(name)
        }
        return names
    }
    readonly property real animationLength: Math.max(beforeView.visible ? beforeView.animationLength : 0,
                                                     afterView.visible ? afterView.animationLength : 0)
    // How many bones the sides' skins have, the larger.
    readonly property int boneCount: Math.max(beforeView.visible ? beforeView.boneCount : 0,
                                              afterView.visible ? afterView.boneCount : 0)
    property int gap: 12     // the theme's spacing, so the two sides sit apart like everything else
    property int margin: 8

    // One loader finished: whether the model opened, what went wrong if not, and how many bones
    // and animations it has.
    signal sideLoaded(bool after, bool ok, string error, int bones, int animations)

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

    // The names one side's model file gives its materials.
    function materialNames(after) {
        return (after ? afterView : beforeView).materialNames
    }

    // Draws one side's parts with the project's own materials: `looks` holds a look like a ball's
    // by the name of the file's material it replaces.
    function setLooks(after, looks) {
        const view = after ? afterView : beforeView
        view.looks = looks || ({})
        view.applyMaterialMode()
    }

    // Moves the camera nearer or further by `factor`.
    function zoomBy(factor) {
        zoom = Math.max(0.05, Math.min(50, zoom * factor))
    }

    // Moves the animation on while playing, starting again after the longer side's end.
    FrameAnimation {
        running: root.playing && root.animationLength > 0 && root.visible
        onTriggered: root.animationTime = (root.animationTime + frameTime * 1000) % root.animationLength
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
        case Qt.Key_Space:
            if (animationName === "")
                return
            playing = !playing
            break
        default: return
        }
        event.accepted = true
    }

    // A map of a Unity material, tiled like its base map, as every map is in Unity's Lit shaders.
    component MapTexture: Texture {
        property Texture base
        scaleU: base ? base.scaleU : 1
        scaleV: base ? base.scaleV : 1
        positionU: base ? base.positionU : 0
        positionV: base ? base.positionV : 0
    }

    // A Unity material as Qt draws it, from a look (see beforeSphere): on a ball, or on a model's
    // part in place of the material the model file holds. Metalness, roughness and occlusion come
    // from one made picture (surfaceMap: red, green and blue), which then carries the numbers too.
    component LookMaterial: PrincipledMaterial {
        id: lookMaterial
        property var look: ({})
        readonly property bool isSpecular: false
        readonly property bool hasSurface: !!look.surfaceMap
        lighting: root.lit && !look.unlit ? PrincipledMaterial.FragmentLighting : PrincipledMaterial.NoLighting
        baseColor: look.baseColor || "white"
        baseColorMap: look.baseMap ? baseTexture : null
        metalness: hasSurface ? 1 : (look.metalness !== undefined ? look.metalness : 0)
        roughness: hasSurface ? 1 : (look.roughness !== undefined ? look.roughness : 0.5)
        metalnessMap: hasSurface ? surfaceTexture : null
        metalnessChannel: Material.R
        roughnessMap: hasSurface ? surfaceTexture : null
        roughnessChannel: Material.G
        occlusionMap: hasSurface ? surfaceTexture : null
        occlusionChannel: Material.B
        occlusionAmount: 1
        normalMap: look.normalMap ? normalTexture : null
        normalStrength: look.normalStrength !== undefined ? look.normalStrength : 1
        heightMap: look.heightMap ? heightTexture : null
        heightChannel: Material.G
        heightAmount: look.height || 0
        emissiveFactor: look.emission ? Qt.vector3d(look.emission.r, look.emission.g, look.emission.b) : Qt.vector3d(0, 0, 0)
        emissiveMap: look.emissionMap ? emissionTexture : null
        opacity: look.opacity !== undefined ? look.opacity : 1
        alphaMode: look.alphaMode === "blend" ? PrincipledMaterial.Blend
                 : look.alphaMode === "mask" ? PrincipledMaterial.Mask : PrincipledMaterial.Opaque
        alphaCutoff: look.cutoff !== undefined ? look.cutoff : 0.5
        cullMode: look.doubleSided ? Material.NoCulling : Material.BackFaceCulling
        clearcoatAmount: look.coat || 0
        clearcoatRoughnessAmount: look.coatRoughness || 0
        clearcoatMap: look.coatMap ? coatTexture : null
        clearcoatChannel: Material.R
        Texture {
            id: baseTexture
            source: lookMaterial.look.baseMap || ""
            scaleU: lookMaterial.look.tiling ? lookMaterial.look.tiling.x : 1
            scaleV: lookMaterial.look.tiling ? lookMaterial.look.tiling.y : 1
            positionU: lookMaterial.look.offset ? lookMaterial.look.offset.x : 0
            positionV: lookMaterial.look.offset ? lookMaterial.look.offset.y : 0
        }
        MapTexture {
            id: normalTexture
            base: baseTexture
            source: lookMaterial.look.normalMap || ""
        }
        MapTexture {
            id: emissionTexture
            base: baseTexture
            source: lookMaterial.look.emissionMap || ""
        }
        MapTexture {
            id: surfaceTexture
            base: baseTexture
            source: lookMaterial.look.surfaceMap || ""
        }
        MapTexture {
            id: heightTexture
            base: baseTexture
            source: lookMaterial.look.heightMap || ""
        }
        MapTexture {
            id: coatTexture
            base: baseTexture
            source: lookMaterial.look.coatMap || ""
        }
    }
    Component {
        id: lookMaterialMaker
        LookMaterial {}
    }

    // The same for Unity's Specular workflow: the shine has a colour of its own (specularColor,
    // specularMap) and its sharpness is glossiness, read from the made picture's green.
    component SpecularLookMaterial: SpecularGlossyMaterial {
        id: specularMaterial
        property var look: ({})
        readonly property bool isSpecular: true
        readonly property bool hasSurface: !!look.surfaceMap
        lighting: root.lit && !look.unlit ? SpecularGlossyMaterial.FragmentLighting : SpecularGlossyMaterial.NoLighting
        albedoColor: look.baseColor || "white"
        albedoMap: look.baseMap ? albedoTexture : null
        specularColor: look.specularColor || Qt.rgba(0.2, 0.2, 0.2, 1)
        specularMap: look.specularMap ? specularTexture : null
        glossiness: hasSurface ? 1 : (look.glossiness !== undefined ? look.glossiness : 0.5)
        glossinessMap: hasSurface ? glossTexture : null
        glossinessChannel: Material.G
        occlusionMap: hasSurface ? glossTexture : null
        occlusionChannel: Material.B
        occlusionAmount: 1
        normalMap: look.normalMap ? specularNormalTexture : null
        normalStrength: look.normalStrength !== undefined ? look.normalStrength : 1
        heightMap: look.heightMap ? specularHeightTexture : null
        heightChannel: Material.G
        heightAmount: look.height || 0
        emissiveFactor: look.emission ? Qt.vector3d(look.emission.r, look.emission.g, look.emission.b) : Qt.vector3d(0, 0, 0)
        emissiveMap: look.emissionMap ? specularEmissionTexture : null
        opacity: look.opacity !== undefined ? look.opacity : 1
        alphaMode: look.alphaMode === "blend" ? SpecularGlossyMaterial.Blend
                 : look.alphaMode === "mask" ? SpecularGlossyMaterial.Mask : SpecularGlossyMaterial.Opaque
        alphaCutoff: look.cutoff !== undefined ? look.cutoff : 0.5
        cullMode: look.doubleSided ? Material.NoCulling : Material.BackFaceCulling
        clearcoatAmount: look.coat || 0
        clearcoatRoughnessAmount: look.coatRoughness || 0
        clearcoatMap: look.coatMap ? specularCoatTexture : null
        clearcoatChannel: Material.R
        Texture {
            id: albedoTexture
            source: specularMaterial.look.baseMap || ""
            scaleU: specularMaterial.look.tiling ? specularMaterial.look.tiling.x : 1
            scaleV: specularMaterial.look.tiling ? specularMaterial.look.tiling.y : 1
            positionU: specularMaterial.look.offset ? specularMaterial.look.offset.x : 0
            positionV: specularMaterial.look.offset ? specularMaterial.look.offset.y : 0
        }
        MapTexture { id: specularTexture; base: albedoTexture; source: specularMaterial.look.specularMap || "" }
        MapTexture { id: glossTexture; base: albedoTexture; source: specularMaterial.look.surfaceMap || "" }
        MapTexture { id: specularNormalTexture; base: albedoTexture; source: specularMaterial.look.normalMap || "" }
        MapTexture { id: specularHeightTexture; base: albedoTexture; source: specularMaterial.look.heightMap || "" }
        MapTexture { id: specularEmissionTexture; base: albedoTexture; source: specularMaterial.look.emissionMap || "" }
        MapTexture { id: specularCoatTexture; base: albedoTexture; source: specularMaterial.look.coatMap || "" }
    }
    Component {
        id: specularLookMaterialMaker
        SpecularLookMaterial {}
    }

    // One side: a scene of its own with a camera that follows the shared numbers.
    component SideView: Item {
        id: side
        property url source
        property var sphere: null
        // C++ clears a ball with an empty value, which arrives here as undefined rather than null.
        readonly property bool hasSphere: !!sphere
        property string title
        property string message
        property bool isAfter: false
        property var extent: null // {lo, hi}, set through root.setExtent
        property var originals: [] // each loaded part's own materials: [{model, materials}]
        property var looks: ({}) // the project's own materials by the name of the file's material, set through root.setLooks
        property var lookMaterials: ({}) // the LookMaterial made for each of those names
        readonly property var materialNames: loader.materials
        readonly property alias pivotRight: pivot.right
        readonly property alias pivotUp: pivot.up
        readonly property var animations: loader.animations
        readonly property real animationLength: loader.animationLength
        readonly property int boneCount: loader.boneCount

        visible: source.toString() !== "" || hasSphere

        // Every part of the loaded model drawn the way useMaterials and lit say, its own materials kept aside
        // so they come back when switched back.
        function applyMaterialMode() {
            if (originals.length === 0) {
                const found = []
                const walk = (node) => {
                    if (!node)
                        return
                    if (node.materials !== undefined && node.geometry !== undefined) {
                        const own = []
                        for (let i = 0; i < node.materials.length; ++i)
                            own.push(node.materials[i])
                        found.push({model: node, materials: own})
                    }
                    const kids = node.children || []
                    for (let i = 0; i < kids.length; ++i)
                        walk(kids[i])
                }
                walk(loader)
                originals = found
            }
            for (const entry of originals) {
                if (!root.useMaterials) {
                    entry.model.materials = [clay]
                    continue
                }
                const shown = []
                for (const material of entry.materials) {
                    const look = material ? side.looks[material.objectName] : undefined
                    if (look) {
                        // Made again when the material changed workflow (Metallic or Specular).
                        let made = side.lookMaterials[material.objectName]
                        if (made && made.isSpecular !== !!look.specular) {
                            made.destroy()
                            made = undefined
                        }
                        if (!made) {
                            made = (look.specular ? specularLookMaterialMaker : lookMaterialMaker).createObject(loader, {look: look})
                            side.lookMaterials[material.objectName] = made
                        } else {
                            made.look = look
                        }
                        shown.push(made)
                        continue
                    }
                    if (material && material.lighting !== undefined)
                        material.lighting = root.lit ? PrincipledMaterial.FragmentLighting : PrincipledMaterial.NoLighting
                    shown.push(material)
                }
                entry.model.materials = shown
            }
        }
        Connections {
            target: root
            function onUseMaterialsChanged() { side.applyMaterialMode() }
            function onLitChanged() { side.applyMaterialMode() }
        }
        Layout.fillWidth: true
        Layout.fillHeight: true
        onSourceChanged: { extent = null; originals = []; forgetLooks() }

        // Lets go of the project's materials, for another file.
        function forgetLooks() {
            for (const name in lookMaterials)
                lookMaterials[name].destroy()
            lookMaterials = ({})
            looks = ({})
        }

        View3D {
            anchors.fill: parent
            camera: camera
            // Lit the way an engine lights it: by the studio around it (studio.hdr, made by
            // tools/make-studio-light.py), which turns with the camera so the side you look at is
            // always the lit one, plus one lamp for shape. Light from a picture spreads reflections
            // the way Unity's does; lamps alone give small hard highlights on black, which looks glossy.
            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Color
                clearColor: root.backgroundColor
                antialiasingMode: SceneEnvironment.MSAA
                antialiasingQuality: SceneEnvironment.High
                lightProbe: Texture { source: "studio.hdr" }
                probeExposure: 0.8
                probeOrientation: Qt.vector3d(0, root.yaw, 0)
                tonemapMode: SceneEnvironment.TonemapModeLinear
                specularAAEnabled: true
            }

            Node {
                id: sceneRoot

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

                    // From above and to the left of the viewer, like the studio's key light:
                    // highlights fall on the model's edges, not the middle of what you look at.
                    DirectionalLight {
                        eulerRotation: Qt.vector3d(-40, -35, 0)
                        brightness: 0.8
                    }
                }
            }

            ModelLoader {
                id: loader
                source: side.hasSphere ? "" : side.source
                animation: root.animationName
                time: root.animationTime
                onStatusChanged: {
                    if (status === ModelLoader.Success) {
                        side.originals = []
                        side.forgetLooks()
                        side.applyMaterialMode()
                        root.sideLoaded(side.isAfter, true, "", boneCount, animations.length)
                    } else if (status === ModelLoader.Error) {
                        root.sideLoaded(side.isAfter, false, errorString, 0, 0)
                    }
                }
            }

            // Plain grey, for "No material".
            PrincipledMaterial {
                id: clay
                baseColor: "#b9b9b9"
                roughness: 0.75
                lighting: root.lit ? PrincipledMaterial.FragmentLighting : PrincipledMaterial.NoLighting
            }

            // A material file on a ball, lit like the models.
            Model {
                visible: side.hasSphere
                source: "#Sphere"
                materials: [!root.useMaterials ? clay : side.hasSphere && side.sphere.specular ? sphereSpecular : sphereMaterial]
                LookMaterial {
                    id: sphereMaterial
                    look: side.sphere || ({})
                }
                SpecularLookMaterial {
                    id: sphereSpecular
                    look: side.sphere || ({})
                }
            }
            } // sceneRoot
        }

        // The edges, drawn over whichever surface is chosen: a copy of the model in plain black, seen
        // through a camera that follows the same numbers, with only its wireframe and a see-through
        // background. Its own copy, so the edges stay black however the surface is drawn; loaded
        // only while Wireframe is on.
        View3D {
            anchors.fill: parent
            visible: root.wireframe
            camera: edgeCamera
            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Transparent
                antialiasingMode: SceneEnvironment.MSAA
                antialiasingQuality: SceneEnvironment.High
                debugSettings: DebugSettings { wireframeEnabled: true }
            }

            Node {
                position: root.center.plus(root.panOffset)
                eulerRotation: Qt.vector3d(root.pitch, root.yaw, 0)
                PerspectiveCamera {
                    id: edgeCamera
                    position: Qt.vector3d(0, 0, root.distance)
                    fieldOfView: root.fieldOfView
                    clipNear: camera.clipNear
                    clipFar: camera.clipFar
                }
            }

            PrincipledMaterial {
                id: ink
                baseColor: "black"
                lighting: PrincipledMaterial.NoLighting
            }

            ModelLoader {
                id: edgeLoader
                source: root.wireframe && !side.hasSphere ? side.source : ""
                animation: root.animationName
                time: root.animationTime
                onStatusChanged: {
                    if (status !== ModelLoader.Success)
                        return
                    const paint = (node) => {
                        if (!node)
                            return
                        if (node.materials !== undefined && node.geometry !== undefined)
                            node.materials = [ink]
                        const kids = node.children || []
                        for (let i = 0; i < kids.length; ++i)
                            paint(kids[i])
                    }
                    paint(edgeLoader)
                }
            }

            Model {
                visible: side.hasSphere
                source: "#Sphere"
                materials: [ink]
            }
        }

        // The bones, over the surface and the edges: a pointed shape from each bone to the one it
        // hangs from, following the model as it moves.
        View3D {
            anchors.fill: parent
            visible: root.showBones && loader.boneCount > 0
            camera: boneCamera
            environment: SceneEnvironment {
                backgroundMode: SceneEnvironment.Transparent
                antialiasingMode: SceneEnvironment.MSAA
                antialiasingQuality: SceneEnvironment.High
            }

            Node {
                position: root.center.plus(root.panOffset)
                eulerRotation: Qt.vector3d(root.pitch, root.yaw, 0)
                PerspectiveCamera {
                    id: boneCamera
                    position: Qt.vector3d(0, 0, root.distance)
                    fieldOfView: root.fieldOfView
                    clipNear: camera.clipNear
                    clipFar: camera.clipFar

                    DirectionalLight {
                        eulerRotation: Qt.vector3d(-25, -20, 0)
                    }
                }
            }
            DirectionalLight {
                eulerRotation: Qt.vector3d(60, -150, 0)
                brightness: 0.4
            }

            Model {
                geometry: BoneShapes { loader: loader }
                materials: [
                    PrincipledMaterial {
                        baseColor: root.boneColor
                        roughness: 0.6
                        cullMode: Material.NoCulling
                    }
                ]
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
            sphere: root.beforeSphere
            title: root.beforeTitle
            message: root.beforeMessage
        }
        SideView {
            id: afterView
            source: root.afterSource
            sphere: root.afterSphere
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
