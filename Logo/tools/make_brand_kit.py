"""Writes the GitEase brand files: logo versions, the outlined wordmark, lockups, an overview sheet, PNGs and the .ico."""
import pathlib
import struct
import sys

import make_capybara_kit as kit

INK = "#1B1D24"
PAPER = "#FFFFFF"
ON_DARK = "#ECEFF8"
APP_DARK = "#23262F"
PRIMARY = ("Blue", "Calm", "Neutral", "Sprout")
PNG_SIZES = (16, 32, 48, 64, 128, 256, 512, 1024)
SMALL_CUT_BELOW = 48


class Font:
    """Reads glyph outlines and advances from a TrueType file, enough to outline a short word."""

    def __init__(self, path):
        self.data = pathlib.Path(path).read_bytes()
        self.tables = {}
        for index in range(self.u16(4)):
            tag, _, offset, _ = struct.unpack(">4sIII", self.data[12 + 16 * index:28 + 16 * index])
            self.tables[tag.decode()] = offset
        self.units = self.u16(self.tables["head"] + 18)
        self.long_loca = self.i16(self.tables["head"] + 50)
        self.metric_count = self.u16(self.tables["hhea"] + 34)
        self.cap_height = self.i16(self.tables["OS/2"] + 88)
        self.segments = self.read_segments()

    def u16(self, at):
        """Returns the unsigned 16-bit value at an offset."""
        return struct.unpack(">H", self.data[at:at + 2])[0]

    def i16(self, at):
        """Returns the signed 16-bit value at an offset."""
        return struct.unpack(">h", self.data[at:at + 2])[0]

    def read_segments(self):
        """Returns the format 4 character map as (end, start, delta, range offset, range offset position) rows."""
        cmap = self.tables["cmap"]
        for index in range(self.u16(cmap + 2)):
            sub = cmap + struct.unpack(">I", self.data[cmap + 8 + 8 * index:cmap + 12 + 8 * index])[0]
            if self.u16(sub) == 4:
                count = self.u16(sub + 6) // 2
                ends, starts = sub + 14, sub + 16 + 2 * count
                deltas, offsets = starts + 2 * count, starts + 4 * count
                return [(self.u16(ends + 2 * i), self.u16(starts + 2 * i), self.i16(deltas + 2 * i),
                         self.u16(offsets + 2 * i), offsets + 2 * i) for i in range(count)]
        raise ValueError("the font has no format 4 character map")

    def glyph_id(self, char):
        """Returns the glyph index of a character, 0 when the font lacks it."""
        code = ord(char)
        for end, start, delta, range_offset, position in self.segments:
            if start <= code <= end:
                if range_offset == 0:
                    return (code + delta) & 0xFFFF
                glyph = self.u16(position + range_offset + 2 * (code - start))
                return (glyph + delta) & 0xFFFF if glyph else 0
        return 0

    def advance(self, glyph):
        """Returns the advance width of a glyph in font units."""
        return self.u16(self.tables["hmtx"] + 4 * min(glyph, self.metric_count - 1))

    def contours(self, glyph, dx=0, dy=0):
        """Returns the glyph's contours as lists of (x, y, on curve), following composite parts."""
        loca, glyf = self.tables["loca"], self.tables["glyf"]
        if self.long_loca:
            start, end = struct.unpack(">II", self.data[loca + 4 * glyph:loca + 4 * glyph + 8])
        else:
            start, end = self.u16(loca + 2 * glyph) * 2, self.u16(loca + 2 * glyph + 2) * 2
        if start == end:
            return []
        at = glyf + start
        count = self.i16(at)
        at += 10
        if count < 0:
            return self.composite(at, dx, dy)
        ends = [self.u16(at + 2 * i) for i in range(count)]
        at += 2 * count
        at += 2 + self.u16(at)
        flags = []
        while len(flags) <= ends[-1]:
            flag = self.data[at]
            at += 1
            flags.append(flag)
            if flag & 8:
                flags.extend([flag] * self.data[at])
                at += 1
        axes = []
        for short, same in ((2, 16), (4, 32)):
            value, values = 0, []
            for flag in flags:
                if flag & short:
                    value += self.data[at] if flag & same else -self.data[at]
                    at += 1
                elif not flag & same:
                    value += self.i16(at)
                    at += 2
                values.append(value)
            axes.append(values)
        points = [(x + dx, y + dy, bool(flag & 1)) for x, y, flag in zip(axes[0], axes[1], flags)]
        return [points[(ends[i - 1] + 1 if i else 0):ends[i] + 1] for i in range(count)]

    def composite(self, at, dx, dy):
        """Returns the contours of a composite glyph; component scaling is not applied."""
        result = []
        while True:
            flags, glyph = self.u16(at), self.u16(at + 2)
            at += 4
            if flags & 1:
                x, y = self.i16(at), self.i16(at + 2)
                at += 4
            else:
                x, y = struct.unpack(">bb", self.data[at:at + 2])
                at += 2
            at += 2 if flags & 8 else 4 if flags & 0x40 else 8 if flags & 0x80 else 0
            result.extend(self.contours(glyph, dx + (x if flags & 2 else 0), dy + (y if flags & 2 else 0)))
            if not flags & 0x20:
                return result


def contour_path(points, place):
    """Returns the path of one quadratic contour; place maps font units to drawing units."""
    count = len(points)
    first = next((i for i, point in enumerate(points) if point[2]), None)
    if first is None:
        origin = ((points[0][0] + points[1][0]) / 2, (points[0][1] + points[1][1]) / 2)
        ordered = points
    else:
        origin, ordered = points[first][:2], points[first + 1:] + points[:first + 1]
    parts = ["M{:.2f} {:.2f}".format(*place(*origin))]
    index = 0
    while index < len(ordered):
        x, y, on = ordered[index]
        if on:
            parts.append("L{:.2f} {:.2f}".format(*place(x, y)))
        else:
            after = ordered[(index + 1) % len(ordered)] if index + 1 < len(ordered) else (*origin, True)
            target = after[:2] if after[2] else ((x + after[0]) / 2, (y + after[1]) / 2)
            parts.append("Q{:.2f} {:.2f} {:.2f} {:.2f}".format(*place(x, y), *place(*target)))
            if after[2]:
                index += 1
        index += 1
    return " ".join(parts) + " Z" if count else ""


def outline(font, text, cap_height, x, baseline):
    """Returns (path data, width, top) of the text outlined with capitals cap_height tall."""
    scale = cap_height / font.cap_height
    parts, pen, top = [], 0, baseline
    for char in text:
        glyph = font.glyph_id(char)

        def place(px, py, pen=pen):
            return x + (pen + px) * scale, baseline - py * scale

        for contour in font.contours(glyph):
            parts.append(contour_path(contour, place))
            top = min(top, min(baseline - point[1] * scale for point in contour))
        pen += font.advance(glyph)
    return " ".join(parts), pen * scale, top


def svg(width, height, content, title, view=None):
    """Returns a complete SVG file."""
    box = view or f"0 0 {width} {height}"
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}" width="{width:.0f}" height="{height:.0f}" role="img">\n'
            f'<title>{title}</title>\n{content}\n</svg>\n')


def primary(shape="Squircle"):
    """Returns the full-colour logo drawing."""
    palette, eyes, mouth, item = PRIMARY
    return kit.drawing(palette, eyes, mouth, item, only_chosen=True, shape_shown=shape)


def two_tone(dark, light):
    """Returns the two-tone logo: a dark tile with the capybara in the light tone."""
    return (f'<path fill="{dark}" d="{kit.tile_path("Squircle")}"/>'
            + kit.line("M128 84 V56", light, 6)
            + f'<ellipse fill="{light}" cx="112" cy="50" rx="16" ry="9" transform="rotate(25 112 50)"/>'
            + f'<ellipse fill="{light}" cx="145" cy="44" rx="17" ry="9.5" transform="rotate(-30 145 44)"/>'
            + f'<ellipse fill="{light}" cx="76" cy="86" rx="11" ry="12"/><ellipse fill="{light}" cx="180" cy="86" rx="11" ry="12"/>'
            + f'<path fill="{light}" d="M58 222 V128 A48 48 0 0 1 106 80 H150 A48 48 0 0 1 198 128 V222 Z"/>'
            + kit.line("M78 122 q9 8 18 0 M160 122 q9 8 18 0", dark, 7)
            + f'<rect fill="{dark}" x="108" y="144" width="40" height="16" rx="8"/>' + kit.line("M128 160 V170", dark, 6)
            + f'<path fill="{dark}" d="{kit.water_path("Squircle", 204, -16)}"/>'
            + kit.line("M56 234 q18 -14 36 0 t36 0 t36 0 t36 0", light, 9))


def small_cut():
    """Returns the simplified logo for sizes under 48 px: bigger face, no blush, one wave."""
    tile, wave, _ = kit.PALETTES[PRIMARY[0]]
    face = (kit.HEAD_ITEMS["Sprout"]
            + f'<ellipse fill="{kit.FUR}" cx="76" cy="86" rx="11" ry="12"/><ellipse fill="{kit.FUR}" cx="180" cy="86" rx="11" ry="12"/>'
            + f'<path fill="{kit.FUR}" d="M58 222 V128 A48 48 0 0 1 106 80 H150 A48 48 0 0 1 198 128 V222 Z"/>'
            + f'<path fill="{kit.MUZZLE}" d="M90 222 V162 A30 30 0 0 1 120 132 H136 A30 30 0 0 1 166 162 V222 Z"/>'
            + f'<rect fill="{kit.INK}" x="106" y="143" width="44" height="19" rx="9.5"/>'
            + kit.line("M77 121 q10 9 20 0 M159 121 q10 9 20 0", kit.INK, 9))
    return (f'<path fill="{tile}" d="{kit.tile_path("Squircle")}"/>'
            + f'<g transform="translate(128 156) scale(1.22) translate(-128 -156)">{face}</g>'
            + f'<path fill="{wave}" d="{kit.water_path("Squircle", 212, -18)}"/>')


def lockups(font):
    """Returns the lockup and wordmark files as {relative path: svg text}."""
    files = {}
    for tone, colour in (("", INK), ("-on-dark", ON_DARK)):
        word, width, top = outline(font, "GitEase", 92, 320, 174)
        files[f"lockup/gitease-lockup-horizontal{tone}.svg"] = svg(
            320 + width, 256, primary() + f'<path id="Wordmark" fill="{colour}" d="{word}"/>', "GitEase")
        word, width, top = outline(font, "GitEase", 64, 0, 0)
        side = max(256, width)
        stacked, _, _ = outline(font, "GitEase", 64, (side - width) / 2, 368)
        files[f"lockup/gitease-lockup-stacked{tone}.svg"] = svg(
            side, 376, f'<g transform="translate({(side - 256) / 2:.2f} 0)">{primary()}</g>'
                       f'<path id="Wordmark" fill="{colour}" d="{stacked}"/>', "GitEase")
        word, width, top = outline(font, "GitEase", 100, 0, 0)
        name = "dark" if not tone else "light"
        files[f"wordmark/gitease-wordmark-{name}.svg"] = svg(
            width, -top, f'<path id="Wordmark" fill="{colour}" d="{word}"/>', "GitEase", f"0 {top:.2f} {width:.2f} {-top:.2f}")
    return files


def sheet(files):
    """Returns the overview sheet that shows every logo version and the colours."""
    def inner(text):
        return text.split("</title>", 1)[1].rsplit("</svg>", 1)[0].replace(' id="', ' data-part="')

    def label(x, y, text, colour="#5B5F6B"):
        return f'<text x="{x}" y="{y}" font-family="Inter, Segoe UI, sans-serif" font-size="20" fill="{colour}">{text}</text>'

    tiles = [("logo/gitease-logo.svg", "Primary"), ("logo/gitease-logo-square.svg", "Square, for stores that mask"),
             ("logo/gitease-logo-small.svg", "Small cut, under 48 px"), ("logo/gitease-logo-black.svg", "Black"),
             ("logo/gitease-logo-white.svg", "White")]
    parts = ['<rect width="1640" height="1180" fill="#F7F7F4"/>', '<rect x="1300" y="40" width="300" height="340" rx="24" fill="#23262F"/>']
    for index, (path, text) in enumerate(tiles):
        x = 60 + index * 316
        parts.append(f'<g transform="translate({x} 62)">{inner(files[path])}</g>' + label(x, 356, text, "#9EA3AE" if text == "White" else "#5B5F6B"))
    parts.append(f'<g transform="translate(60 440) scale(0.8)">{inner(files["lockup/gitease-lockup-horizontal.svg"])}</g>')
    parts.append('<rect x="820" y="410" width="780" height="270" rx="24" fill="#23262F"/>')
    parts.append(f'<g transform="translate(860 440) scale(0.8)">{inner(files["lockup/gitease-lockup-horizontal-on-dark.svg"])}</g>')
    parts.append(f'<g transform="translate(60 740) scale(0.7)">{inner(files["lockup/gitease-lockup-stacked.svg"])}</g>')
    swatches = [("Tile blue", kit.PALETTES["Blue"][0]), ("Water", kit.PALETTES["Blue"][1]), ("Water light", kit.PALETTES["Blue"][2]),
                ("Fur", kit.FUR), ("Muzzle", kit.MUZZLE), ("Ear", kit.EAR_INNER), ("Ink", kit.INK), ("Blush", kit.BLUSH),
                ("Leaf", "#3DBB62"), ("Leaf light", "#6EE08A"), ("Wordmark", INK), ("App dark", APP_DARK)]
    for index, (name, colour) in enumerate(swatches):
        x, y = 420 + (index % 6) * 200, 760 + (index // 6) * 190
        parts.append(f'<rect x="{x}" y="{y}" width="170" height="100" rx="16" fill="{colour}"/>'
                     + label(x, y + 128, name) + label(x, y + 154, colour))
    return svg(1640, 1180, "\n".join(parts), "GitEase brand sheet")


def write_svgs(root):
    """Writes every vector file of the kit under root/brand and returns that folder."""
    brand = root / "brand"
    font = Font(root.parent / "resources" / "fonts" / "Inter-Bold.ttf")
    files = {
        "logo/gitease-logo.svg": svg(256, 256, primary(), "GitEase"),
        "logo/gitease-logo-square.svg": svg(256, 256, primary("Square"), "GitEase"),
        "logo/gitease-logo-small.svg": svg(256, 256, small_cut(), "GitEase"),
        "logo/gitease-logo-standalone.svg": svg(256, 256, primary("Standalone"), "GitEase", "0 20 256 256"),
        "logo/gitease-logo-black.svg": svg(256, 256, two_tone("#000000", PAPER), "GitEase"),
        "logo/gitease-logo-white.svg": svg(256, 256, two_tone(PAPER, "#000000"), "GitEase"),
    }
    files.update(lockups(font))
    files["brand-sheet.svg"] = sheet(files)
    for name, text in files.items():
        (brand / name).parent.mkdir(parents=True, exist_ok=True)
        (brand / name).write_text(text, encoding="utf-8")
    return brand


def write_icons(root, large_png, small_png):
    """Scales the two 1024 px renders into the PNG set and the Windows .ico."""
    from PIL import Image

    folder = root / "brand" / "png"
    folder.mkdir(parents=True, exist_ok=True)
    large, small = Image.open(large_png).convert("RGBA"), Image.open(small_png).convert("RGBA")
    scaled = {}
    for size in PNG_SIZES:
        source = small if size < SMALL_CUT_BELOW else large
        scaled[size] = source.resize((size, size), Image.LANCZOS)
        scaled[size].save(folder / f"gitease-{size}.png")
    scaled[256].save(folder / "gitease.ico", format="ICO",
                     append_images=[scaled[size] for size in (16, 32, 48, 64, 128)],
                     sizes=[(size, size) for size in (16, 32, 48, 64, 128, 256)])


if __name__ == "__main__":
    logo_root = pathlib.Path(sys.argv[2])
    if sys.argv[1] == "svg":
        write_svgs(logo_root)
    else:
        write_icons(logo_root, sys.argv[3], sys.argv[4])
