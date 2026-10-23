#!/usr/bin/env python3
"""Makes the files of the tutorial's practice project (docs/07, Tutorial).

Every file is generated here from numbers alone, so nothing copyrighted or downloaded ships: a sea
sound (.wav), a melody (.mid), a Unity Shader Graph, a lighthouse model (.obj), Unity materials and
the textures they use (.png), and a cover picture. Most come in two or three versions, so the
practice history has real changes to show. The files are written to resources/tutorial/files/,
where resources/tutorial/<language>/practice.json names them with {"file": "<name>"}.

Run it again after changing it; the output is the same on every run and every computer.

    python tools/make-practice-files.py
"""

import hashlib
import json
import math
import pathlib
import random
import struct
import zlib

OUT = pathlib.Path(__file__).resolve().parent.parent / "resources" / "tutorial" / "files"


def guid(name: str) -> str:
    """A Unity asset id that is the same on every run: 32 hex digits from the asset's name."""
    return hashlib.md5(("gitease-practice/" + name).encode()).hexdigest()


def write(name: str, data: bytes) -> None:
    (OUT / name).write_bytes(data)


def text(lines) -> bytes:
    return ("\n".join(lines) + "\n").encode()


# --- Pictures ------------------------------------------------------------------------------------

def png(width: int, height: int, pixel) -> bytes:
    """A PNG of `width` x `height`, each pixel's (r, g, b) from pixel(x, y)."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            rows.extend(bytes(pixel(x, y)))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b"")


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def cover(coloured: bool) -> bytes:
    """The book cover: a lighthouse on a rock in the sea; a pencil sketch first, then in colour."""
    width, height = 240, 160

    def pixel(x, y):
        sea_line = 112 + 4 * math.sin(x / 14)
        half = 8 + (y - 46) / 66 * 4  # the tower narrows towards the lamp
        in_tower = 46 <= y <= 112 and abs(x - 120) <= half
        in_lamp = 110 <= x <= 130 and 32 <= y < 46
        in_rock = y > 104 and (x - 120) ** 2 / 40 ** 2 + (y - 118) ** 2 / 14 ** 2 <= 1
        beam = coloured and not in_lamp and abs(y - 39) <= 2 + abs(x - 120) * 0.04 and (x < 110 or x > 130)
        if not coloured:
            paper = (246, 243, 236)
            ink = (70, 70, 70)
            if in_lamp or in_tower or in_rock:
                edge = (in_tower and abs(x - 120) >= half - 1.2) or (in_lamp and (y in (32, 45) or x in (110, 130)))
                return ink if edge or (in_rock and (x + y) % 7 == 0) else paper
            if abs(y - sea_line) < 1.2:
                return ink
            return paper
        if in_lamp:
            return (255, 214, 92)
        if in_tower:
            stripe = int((y - 46) / 11) % 2 == 0
            return (214, 64, 58) if stripe else (244, 240, 232)
        if in_rock:
            return (96, 86, 80)
        if beam:
            return (255, 236, 150)
        if y > sea_line:
            return mix((48, 126, 170), (20, 60, 104), (y - 112) / 48)
        return mix((26, 34, 74), (232, 150, 112), y / 112)

    return png(width, height, pixel)


def bricks(weathered: bool) -> bytes:
    """A tiling brick texture for the lighthouse; weathered gets moss in the joints."""
    size = 64
    rng = random.Random(7)
    noise = [[rng.random() for _ in range(size)] for _ in range(size)]

    def pixel(x, y):
        row = y // 8
        shift = 8 if row % 2 else 0
        joint = y % 8 == 7 or (x + shift) % 16 == 15
        if joint:
            return (84, 120, 70) if weathered and noise[y][x] > 0.5 else (196, 190, 178)
        shade = 0.85 + 0.3 * noise[y][x]
        base = (176, 74, 58) if ((x + shift) // 16 + row) % 3 else (150, 62, 50)
        return tuple(min(255, int(c * shade)) for c in base)

    return png(size, size, pixel)


# --- Sound ---------------------------------------------------------------------------------------

def waves_wav() -> bytes:
    """About a second of sea: soft rolling noise with a low hum under it, 16-bit mono at 22050 Hz."""
    rate, seconds = 22050, 1.2
    rng = random.Random(11)
    samples = bytearray()
    smooth = 0.0
    count = int(rate * seconds)
    for i in range(count):
        t = i / rate
        smooth += (rng.uniform(-1, 1) - smooth) * 0.08  # filtered noise: the hiss of water
        swell = 0.55 + 0.45 * math.sin(2 * math.pi * 0.8 * t - math.pi / 2)
        hum = 0.18 * math.sin(2 * math.pi * 110 * t)
        fade = min(1.0, t / 0.1, (seconds - t) / 0.2)
        value = (smooth * 1.6 * swell + hum) * fade
        samples += struct.pack("<h", int(max(-1.0, min(1.0, value)) * 22000))
    header = b"RIFF" + struct.pack("<I", 36 + len(samples)) + b"WAVE"
    header += b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
    header += b"data" + struct.pack("<I", len(samples))
    return header + bytes(samples)


def midi(notes, tempo_bpm: int = 96, name: str = "Lighthouse theme") -> bytes:
    """A one-track MIDI file playing `notes`, each (pitch, beats), on a piano."""
    ticks = 480

    def var(value: int) -> bytes:
        out = [value & 0x7F]
        value >>= 7
        while value:
            out.append((value & 0x7F) | 0x80)
            value >>= 7
        return bytes(reversed(out))

    track = bytearray()
    track += b"\x00\xff\x03" + var(len(name)) + name.encode()
    track += b"\x00\xff\x51\x03" + struct.pack(">I", 60_000_000 // tempo_bpm)[1:]
    track += b"\x00\xc0\x00"  # piano
    for pitch, beats in notes:
        length = int(beats * ticks)
        if pitch is None:  # a rest: wait before the next note
            track += var(length) + b"\xff\x01\x00"
            continue
        track += b"\x00" + bytes([0x90, pitch, 84])
        track += var(length) + bytes([0x80, pitch, 0])
    track += b"\x00\xff\x2f\x00"
    return b"MThd" + struct.pack(">IHHH", 6, 0, 1, ticks) + b"MTrk" + struct.pack(">I", len(track)) + bytes(track)


THEME = [(64, 1), (67, 1), (69, 2), (67, 1), (64, 1), (62, 2), (60, 1), (62, 1), (64, 1), (67, 1), (64, 4)]
THEME_LONGER = THEME + [(69, 1), (71, 1), (72, 2), (71, 1), (69, 1), (67, 4)]
THEME_STORMY = [(57, 0.5), (60, 0.5), (64, 1), (63, 1), (60, 0.5), (57, 0.5), (56, 2), (57, 0.5), (60, 0.5), (63, 1), (62, 1), (57, 4)]


# --- 3D ------------------------------------------------------------------------------------------

def lighthouse_obj(with_gallery: bool) -> bytes:
    """A lighthouse: a tapering tower, a lamp room and a roof; the second version adds a gallery ring."""
    lines = ["# Lighthouse, made by GitEase's practice project", "mtllib Lighthouse.mtl", "o Lighthouse"]
    vertices, faces = [], []
    sides = 12

    def ring(radius, height):
        start = len(vertices) + 1
        for i in range(sides):
            a = 2 * math.pi * i / sides
            vertices.append((radius * math.cos(a), height, radius * math.sin(a)))
        return start

    def band(lower, upper):
        for i in range(sides):
            j = (i + 1) % sides
            faces.append((lower + i, lower + j, upper + j, upper + i))

    def cap(start, centre_height, upward=True):
        vertices.append((0.0, centre_height, 0.0))
        centre = len(vertices)
        for i in range(sides):
            j = (i + 1) % sides
            faces.append((start + i, start + j, centre) if not upward else (start + j, start + i, centre))

    base = ring(1.0, 0.0)
    top = ring(0.62, 4.0)
    band(base, top)
    cap(base, 0.0, upward=False)
    lamp_bottom = ring(0.5, 4.0)
    lamp_top = ring(0.5, 4.8)
    band(lamp_bottom, lamp_top)
    roof = ring(0.66, 4.8)
    cap(roof, 5.5)
    if with_gallery:
        inner = ring(0.62, 3.95)
        outer = ring(0.95, 3.95)
        outer_low = ring(0.95, 3.8)
        band(inner, outer)
        band(outer, outer_low)
    lines += ["v %.4f %.4f %.4f" % v for v in vertices]
    lines += ["usemtl Lighthouse", "s 1"]
    lines += ["f " + " ".join(str(i) for i in face) for face in faces]
    return text(lines)


def lighthouse_mtl() -> bytes:
    return text(["# The model's own colours; in Unity, Lighthouse.mat is used instead", "newmtl Lighthouse",
                 "Kd 0.9 0.9 0.88", "Ks 0.1 0.1 0.1", "Ns 20"])


# --- Unity ---------------------------------------------------------------------------------------

def meta(name: str, importer: str = "DefaultImporter") -> bytes:
    """The .meta Unity writes beside every asset: its id, which other files use to point at it."""
    lines = ["fileFormatVersion: 2", "guid: " + guid(name)]
    if importer == "TextureImporter":
        lines += ["TextureImporter:", "  serializedVersion: 12", "  mipmaps:", "    enableMipMap: 1", "  textureType: 0",
                  "  wrapU: 0", "  wrapV: 0", "  filterMode: 1", "  userData: ", "  assetBundleName: ", "  assetBundleVariant: "]
    elif importer == "ModelImporter":
        lines += ["ModelImporter:", "  serializedVersion: 22200", "  materials:", "    materialImportMode: 2",
                  "  globalScale: 1", "  userData: ", "  assetBundleName: ", "  assetBundleVariant: "]
    elif importer == "ScriptedImporter":
        lines += ["ScriptedImporter:", "  internalIDToNameTable: []", "  externalObjects: {}", "  serializedVersion: 2",
                  "  userData: ", "  assetBundleName: ", "  assetBundleVariant: ",
                  "  script: {fileID: 11500000, guid: 625f186215c104763be7675aa2d941aa, type: 3}"]
    else:
        lines += ["NativeFormatImporter:", "  externalObjects: {}", "  mainObjectFileID: 2100000", "  userData: ",
                  "  assetBundleName: ", "  assetBundleVariant: "]
    return text(lines)


def material(name: str, shader: str, colour, texture: str = "", extra_floats=None) -> bytes:
    """A Unity material: `shader` is the Standard shader (built in) or a Shader Graph's asset name."""
    if shader == "Standard":
        shader_ref = "{fileID: 46, guid: 0000000000000000f000000000000000, type: 0}"
    else:
        shader_ref = "{fileID: -6465566751694194690, guid: %s, type: 3}" % guid(shader)
    texture_ref = "{fileID: 2800000, guid: %s, type: 3}" % guid(texture) if texture else "{fileID: 0}"
    floats = {"_Glossiness": 0.35, "_Metallic": 0.0}
    floats.update(extra_floats or {})
    r, g, b = colour
    lines = ["%YAML 1.1", "%TAG !u! tag:unity3d.com,2011:", "--- !u!21 &2100000", "Material:", "  serializedVersion: 8",
             "  m_ObjectHideFlags: 0", "  m_Name: " + name, "  m_Shader: " + shader_ref, "  m_ValidKeywords: []",
             "  m_SavedProperties:", "    serializedVersion: 3", "    m_TexEnvs:", "    - _MainTex:",
             "        m_Texture: " + texture_ref, "        m_Scale: {x: 2, y: 4}", "        m_Offset: {x: 0, y: 0}", "    m_Ints: []",
             "    m_Floats:"]
    lines += ["    - %s: %s" % (key, value) for key, value in floats.items()]
    lines += ["    m_Colors:", "    - _Color: {r: %s, g: %s, b: %s, a: 1}" % (r, g, b)]
    return text(lines)


def shader_graph(calm: bool) -> bytes:
    """A small Unity Shader Graph for the sea: two colours mixed by a Fresnel, and how smooth it is."""
    objects = []
    nodes = []

    def ref(object_id):
        return {"m_Id": object_id}

    def slot(node, kind, number, name, output, extra=None):
        object_id = "%s-s%d" % (node, number)
        body = {"m_SGVersion": 0, "m_Type": "UnityEditor.ShaderGraph." + kind, "m_ObjectId": object_id, "m_Id": number,
                "m_DisplayName": name, "m_SlotType": 1 if output else 0, "m_Hidden": False,
                "m_ShaderOutputName": name.replace(" ", ""), "m_StageCapability": 3}
        body.update(extra or {})
        objects.append(body)
        return object_id

    def node(object_id, kind, name, x, y, width, slots, group="", extra=None):
        body = {"m_SGVersion": 0, "m_Type": "UnityEditor.ShaderGraph." + kind, "m_ObjectId": object_id, "m_Group": ref(group),
                "m_Name": name,
                "m_DrawState": {"m_Expanded": True, "m_Position": {"serializedVersion": "2", "x": x, "y": y, "width": width, "height": 100.0}},
                "m_Slots": [ref(s) for s in slots], "synonyms": [], "m_Precision": 0, "m_PreviewExpanded": False, "m_PreviewMode": 0,
                "m_CustomColors": {"m_SerializableColors": []}}
        body.update(extra or {})
        objects.append(body)
        nodes.append(object_id)

    def prop(object_id, kind, name, reference, value):
        objects.append({"m_SGVersion": 1, "m_Type": "UnityEditor.ShaderGraph.Internal." + kind, "m_ObjectId": object_id,
                        "m_Guid": {"m_GuidSerialized": guid(object_id)}, "m_Name": name, "m_DefaultReferenceName": reference,
                        "m_OverrideReferenceName": "", "m_GeneratePropertyBlock": True, "m_Precision": 0, "m_Hidden": False,
                        "m_Value": value})

    def property_node(object_id, prop_id, kind, x, y, group):
        out = slot(object_id, kind, 0, "Out", True)
        node(object_id, "PropertyNode", "Property", x, y, 150, [out], group, {"m_Property": ref(prop_id)})

    def block(object_id, descriptor, kind, name, value):
        node(object_id, "BlockNode", descriptor, 0, 0, 0, [slot(object_id, kind, 0, name, False, value)], "",
             {"m_SerializedDescriptor": descriptor})

    def vec(*numbers):
        return dict(zip("xyzw", numbers))

    colour = "group-colour"
    prop("prop-deep", "ColorShaderProperty", "Deep Colour", "_DeepColour", {"r": 0.04, "g": 0.18, "b": 0.34, "a": 1})
    prop("prop-shallow", "ColorShaderProperty", "Shallow Colour", "_ShallowColour",
         {"r": 0.30, "g": 0.78, "b": 0.80, "a": 1} if calm else {"r": 0.22, "g": 0.62, "b": 0.72, "a": 1})
    property_node("node-deep", "prop-deep", "Vector4MaterialSlot", -820, -330, colour)
    property_node("node-shallow", "prop-shallow", "Vector4MaterialSlot", -820, -260, colour)
    node("node-fresnel", "FresnelNode", "Fresnel Effect", -820, -170, 170,
         [slot("node-fresnel", "NormalMaterialSlot", 0, "Normal", False, {"m_Space": 2}),
          slot("node-fresnel", "ViewDirectionMaterialSlot", 1, "View Dir", False, {"m_Space": 2}),
          slot("node-fresnel", "Vector1MaterialSlot", 2, "Power", False, {"m_Value": 3.0 if calm else 5.0}),
          slot("node-fresnel", "Vector1MaterialSlot", 3, "Out", True, {"m_Value": 0.0})], colour)
    node("node-lerp", "LerpNode", "Lerp", -520, -280, 130,
         [slot("node-lerp", "DynamicVectorMaterialSlot", 0, "A", False, {"m_Value": vec(0, 0, 0, 0)}),
          slot("node-lerp", "DynamicVectorMaterialSlot", 1, "B", False, {"m_Value": vec(1, 1, 1, 1)}),
          slot("node-lerp", "DynamicVectorMaterialSlot", 2, "T", False, {"m_Value": vec(0, 0, 0, 0)}),
          slot("node-lerp", "DynamicVectorMaterialSlot", 3, "Out", True, {"m_Value": vec(0, 0, 0, 0)})], colour)
    block("block-position", "VertexDescription.Position", "PositionMaterialSlot", "Position", {"m_Space": 0})
    block("block-vnormal", "VertexDescription.Normal", "NormalMaterialSlot", "Normal", {"m_Space": 0})
    block("block-tangent", "VertexDescription.Tangent", "TangentMaterialSlot", "Tangent", {"m_Space": 0})
    block("block-color", "SurfaceDescription.BaseColor", "ColorRGBMaterialSlot", "Base Color", {"m_Value": vec(0.5, 0.5, 0.5), "m_ColorMode": 0})
    block("block-metallic", "SurfaceDescription.Metallic", "Vector1MaterialSlot", "Metallic", {"m_Value": 0.0})
    block("block-smoothness", "SurfaceDescription.Smoothness", "Vector1MaterialSlot", "Smoothness", {"m_Value": 0.7 if calm else 0.9})

    def edge(source, source_port, target, target_port):
        return {"m_OutputSlot": {"m_Node": ref(source), "m_SlotId": source_port}, "m_InputSlot": {"m_Node": ref(target), "m_SlotId": target_port}}

    edges = [edge("node-deep", 0, "node-lerp", 0), edge("node-shallow", 0, "node-lerp", 1), edge("node-fresnel", 3, "node-lerp", 2),
             edge("node-lerp", 3, "block-color", 0)]
    objects.append({"m_SGVersion": 0, "m_Type": "UnityEditor.ShaderGraph.GroupData", "m_ObjectId": colour, "m_Title": "Water colour",
                    "m_Position": {"x": -840.0, "y": -370.0}})
    objects.append({"m_SGVersion": 0, "m_Type": "UnityEditor.ShaderGraph.StickyNoteData", "m_ObjectId": "note-colour",
                    "m_Title": "Colour", "m_Content": "Calmer, lighter sea for the morning scene." if calm else "Deep sea at night.",
                    "m_TextSize": 0, "m_Theme": 0, "m_Position": {"x": -820.0, "y": 0.0, "width": 230.0, "height": 100.0},
                    "m_Group": ref("")})
    objects.append({"m_SGVersion": 0, "m_Type": "UnityEditor.Rendering.Universal.ShaderGraph.UniversalTarget", "m_ObjectId": "target-urp",
                    "m_ActiveSubTarget": ref("target-lit"), "m_SurfaceType": 0, "m_AlphaClip": False, "m_TwoSided": False})
    objects.append({"m_SGVersion": 0, "m_Type": "UnityEditor.Rendering.Universal.ShaderGraph.UniversalLitSubTarget",
                    "m_ObjectId": "target-lit", "m_WorkflowMode": 1})
    root = {"m_SGVersion": 3, "m_Type": "UnityEditor.ShaderGraph.GraphData", "m_ObjectId": "graph",
            "m_Properties": [ref("prop-deep"), ref("prop-shallow")], "m_Keywords": [], "m_Dropdowns": [],
            "m_Nodes": [ref(n) for n in nodes], "m_GroupDatas": [ref(colour)], "m_StickyNoteDatas": [ref("note-colour")],
            "m_Edges": edges,
            "m_VertexContext": {"m_Position": {"x": 0.0, "y": -360.0},
                                "m_Blocks": [ref("block-position"), ref("block-vnormal"), ref("block-tangent")]},
            "m_FragmentContext": {"m_Position": {"x": 0.0, "y": -160.0},
                                  "m_Blocks": [ref("block-color"), ref("block-metallic"), ref("block-smoothness")]},
            "m_Path": "Shader Graphs", "m_OutputNode": ref(""), "m_ActiveTargets": [ref("target-urp")]}
    out = json.dumps(root, indent=4) + "\n"
    for item in objects:
        out += "\n" + json.dumps(item, indent=4) + "\n"
    return out.encode()


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.iterdir():
        old.unlink()
    write("Cover-1.png", cover(False))
    write("Cover-2.png", cover(True))
    write("Bricks-1.png", bricks(False))
    write("Bricks-2.png", bricks(True))
    write("Bricks.png.meta", meta("Assets/Textures/Bricks.png", "TextureImporter"))
    write("Waves.wav", waves_wav())
    write("Theme-1.mid", midi(THEME))
    write("Theme-2.mid", midi(THEME_LONGER))
    write("Theme-stormy.mid", midi(THEME_STORMY, 120, "Lighthouse theme (stormy)"))
    write("Lighthouse-1.obj", lighthouse_obj(False))
    write("Lighthouse-2.obj", lighthouse_obj(True))
    write("Lighthouse.mtl", lighthouse_mtl())
    write("Lighthouse.obj.meta", meta("Assets/Models/Lighthouse.obj", "ModelImporter"))
    write("Water-1.shadergraph", shader_graph(False))
    write("Water-2.shadergraph", shader_graph(True))
    write("Water.shadergraph.meta", meta("Assets/Shaders/Water.shadergraph", "ScriptedImporter"))
    write("Lighthouse-1.mat", material("Lighthouse", "Standard", (0.92, 0.9, 0.86), "Assets/Textures/Bricks.png"))
    write("Lighthouse-2.mat", material("Lighthouse", "Standard", (0.95, 0.42, 0.36), "Assets/Textures/Bricks.png"))
    write("Lighthouse-3.mat", material("Lighthouse", "Standard", (0.36, 0.55, 0.95), "Assets/Textures/Bricks.png", {"_Glossiness": 0.6}))
    write("Lighthouse.mat.meta", meta("Assets/Materials/Lighthouse.mat"))
    write("Water.mat", material("Water", "Assets/Shaders/Water.shadergraph", (1, 1, 1)))
    write("Water.mat.meta", meta("Assets/Materials/Water.mat"))
    total = sum(f.stat().st_size for f in OUT.iterdir())
    print("wrote %d files, %.1f KB, to %s" % (len(list(OUT.iterdir())), total / 1024, OUT))


if __name__ == "__main__":
    main()
