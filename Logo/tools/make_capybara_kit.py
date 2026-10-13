"""Writes the GitEase capybara parts kit: a layered master SVG, one SVG per emotion and a contact sheet.

With a second folder it also writes the faces the app shows, without a tile, into that folder, and
parts.json, from which the app draws a capybara of any colours, eyes, mouth and head item."""
import json
import math
import pathlib
import sys

FUR = "#D9A066"
MUZZLE = "#EDC597"
EAR_INNER = "#B97C45"
INK = "#4A2E1F"
BLUSH = "#F4978E"
WHITE = "#FFFFFF"
PINK = "#FF5C8A"
YELLOW = "#FEE75C"
TEAR = "#7EC8F2"
LEFT_EYE = (87, 124)
RIGHT_EYE = (169, 124)

PALETTES = {
    "Blue": ("#1F74C2", "#5AAEF5", "#8CC8FA"),
    "Blurple": ("#5865F2", "#8EA1FF", "#B9C4FF"),
    "Dark": ("#23262F", "#2DD4BF", "#7DE8DA"),
    "Navy": ("#1B2550", "#4C6FFF", "#8FA6FF"),
    "Pink": ("#F78FB3", "#7EC8F2", "#BFE6FB"),
    "Mint": ("#7FD8A6", "#3FA9D6", "#8FD3EE"),
    "Sky": ("#8FD3FF", "#4AA3EA", "#2B7FD6"),
    "Red": ("#E5484D", "#7EC8F2", "#BFE6FB"),
}


def star(cx, cy, outer, inner):
    """Returns the points of a five-pointed star with one point up."""
    points = []
    for index in range(10):
        radius = outer if index % 2 == 0 else inner
        angle = math.radians(-90 + index * 36)
        points.append(f"{cx + radius * math.cos(angle):.1f},{cy + radius * math.sin(angle):.1f}")
    return " ".join(points)


def line(d, colour=INK, width=7):
    """Returns a round-capped stroke."""
    return (f'<path fill="none" stroke="{colour}" stroke-width="{width}" stroke-linecap="round" '
            f'stroke-linejoin="round" d="{d}"/>')


def dot(centre, radius, colour=INK):
    """Returns a filled circle."""
    return f'<circle fill="{colour}" cx="{centre[0]}" cy="{centre[1]}" r="{radius}"/>'


def both(shape):
    """Returns shape(centre, side) for the left and the right eye; side is -1 left, 1 right."""
    return shape(LEFT_EYE, -1) + shape(RIGHT_EYE, 1)


def arc_down(centre, _side=0, lift=0):
    """Returns a closed, resting eye."""
    return line(f"M{centre[0] - 9} {centre[1] - 2 + lift} q9 8 18 0")


def arc_up(centre, _side=0):
    """Returns a closed, smiling eye."""
    return line(f"M{centre[0] - 9} {centre[1] + 3} q9 -10 18 0")


def brow(centre, side, inner_rise):
    """Returns an eyebrow whose inner end sits inner_rise above its outer end."""
    outer_x, inner_x = centre[0] + side * 11, centre[0] - side * 11
    return line(f"M{outer_x} {centre[1] - 12} L{inner_x} {centre[1] - 12 - inner_rise}", width=6)


HEART = "M0 9 C-14 -1 -12 -11 -5 -11 C-2 -11 0 -9 0 -6 C0 -9 2 -11 5 -11 C12 -11 14 -1 0 9 Z"

EYES = {
    "Calm": both(arc_down),
    "Happy": both(arc_up),
    "Open": both(lambda c, s: dot(c, 7)),
    "Sparkle": both(lambda c, s: dot(c, 11) + dot((c[0] - 3, c[1] - 4), 4, WHITE) + dot((c[0] + 4, c[1] + 4), 2, WHITE)),
    "Wink": dot(LEFT_EYE, 7) + arc_up(RIGHT_EYE),
    "Deadpan": both(lambda c, s: line(f"M{c[0] - 9} {c[1]} h18")),
    "SideEye": both(lambda c, s: line(f"M{c[0] - 9} {c[1] - 4} h18") + dot((c[0] + 5, c[1] + 4), 5)),
    "Laugh": both(lambda c, s: line(f"M{c[0] - s * 8} {c[1] - 8} l{s * 16} 8 l{-s * 16} 8")),
    "Surprised": both(lambda c, s: f'<circle fill="{WHITE}" stroke="{INK}" stroke-width="5" cx="{c[0]}" cy="{c[1]}" r="9"/>'
                      + dot(c, 3)),
    "Love": both(lambda c, s: f'<path fill="{PINK}" transform="translate({c[0]} {c[1] + 1}) scale(1.15)" d="{HEART}"/>'),
    "Starstruck": both(lambda c, s: dot(c, 12) + f'<polygon fill="{YELLOW}" points="{star(c[0], c[1], 8.5, 4)}"/>'),
    "Sad": both(lambda c, s: arc_down(c, lift=4) + brow(c, s, 7)),
    "Worried": both(lambda c, s: dot((c[0], c[1] + 3), 6) + brow(c, s, 7))
               + f'<path fill="{TEAR}" d="M190 96 C196 106 198 110 198 114 A8 8 0 0 1 182 114 C182 110 184 106 190 96 Z"/>',
    "Crying": both(lambda c, s: f'<rect fill="{TEAR}" x="{c[0] - 5}" y="{c[1] + 2}" width="10" height="50" rx="5"/>'
                   + arc_down(c)),
    "Angry": both(lambda c, s: dot((c[0], c[1] + 4), 6) + brow(c, s, -9)),
    "Dizzy": both(lambda c, s: line(f"M{c[0] - 7} {c[1] - 7} l14 14 m0 -14 l-14 14")),
    "Asleep": both(arc_down) + line("M204 52 h16 l-16 18 h16", WHITE, 6) + line("M228 28 h10 l-10 12 h10", WHITE, 5),
}

NOSE_PAD = f'<rect fill="{INK}" x="108" y="144" width="40" height="16" rx="8"/>'
CLEFT = line("M128 160 V170", width=6)
LONG_CLEFT = line("M128 160 V178", width=6)
SMILE = line("M128 170 q-8 9 -18 2 M128 170 q8 9 18 2", width=6)

MOUTHS = {
    "Neutral": CLEFT,
    "Smile": CLEFT + SMILE,
    "Open": CLEFT + f'<path fill="{INK}" d="M113 171 H143 A15 15 0 0 1 113 171 Z"/>'
            + f'<ellipse fill="{PINK}" cx="128" cy="181" rx="7" ry="4"/>',
    "Tongue": CLEFT + f'<rect fill="{PINK}" x="122" y="171" width="12" height="13" rx="6"/>' + SMILE,
    "Teeth": CLEFT + f'<rect fill="{WHITE}" x="121" y="172" width="6.5" height="9" rx="2"/>'
             + f'<rect fill="{WHITE}" x="128.5" y="172" width="6.5" height="9" rx="2"/>' + SMILE,
    "Smirk": CLEFT + line("M128 170 q10 8 20 -2", width=6),
    "Frown": LONG_CLEFT + line("M114 184 q14 -13 28 0", width=6),
    "Wavy": LONG_CLEFT + line("M108 181 q4 -7 8 0 t8 0 t8 0 t8 0 t8 0", width=6),
    "Gasp": LONG_CLEFT + f'<ellipse fill="{INK}" cx="128" cy="181" rx="6" ry="7"/>',
}

HEAD_ITEMS = {
    "Sprout": line("M128 84 V56", "#3DBB62", 6)
              + '<ellipse fill="#3DBB62" cx="112" cy="50" rx="16" ry="9" transform="rotate(25 112 50)"/>'
              + '<ellipse fill="#6EE08A" cx="145" cy="44" rx="17" ry="9.5" transform="rotate(-30 145 44)"/>',
    "Bird": '<path fill="#F5C63A" d="M112 60 L96 52 L100 70 Z"/>' + dot((128, 62), 20, YELLOW)
            + '<ellipse fill="#F5C63A" cx="121" cy="68" rx="9" ry="6"/>'
            + '<path fill="#FF9F43" d="M146 56 L160 62 L146 68 Z"/>' + dot((137, 56), 3),
    "Flower": line("M128 84 V62", "#3DBB62", 6)
              + "".join(dot((round(128 + 14 * math.sin(math.radians(a)), 1), round(50 - 14 * math.cos(math.radians(a)), 1)), 9, "#FF8FC7")
                        for a in range(0, 360, 72)) + dot((128, 50), 7, YELLOW),
    "Mushroom": '<rect fill="#FFF3DC" x="120" y="54" width="16" height="30" rx="6"/>'
                + '<path fill="#ED4245" d="M102 60 A26 26 0 0 1 154 60 A5 5 0 0 1 149 65 H107 A5 5 0 0 1 102 60 Z"/>'
                + dot((117, 50), 4.5, "#FFF3DC") + dot((133, 44), 5, "#FFF3DC") + dot((143, 55), 3.5, "#FFF3DC"),
    "Star": f'<polygon fill="{YELLOW}" stroke="{YELLOW}" stroke-width="6" stroke-linejoin="round" points="{star(128, 52, 20, 9.5)}"/>',
    "Heart": f'<path fill="{PINK}" d="M128 76 C98 56 102 30 118 30 C124 30 128 35 128 39 C128 35 132 30 138 30 C154 30 158 56 128 76 Z"/>',
    "Orange": '<ellipse fill="#3DBB62" cx="142" cy="38" rx="11" ry="6" transform="rotate(-25 142 38)"/>' + dot((128, 60), 19, "#FF9F43"),
    "Crown": f'<path fill="{YELLOW}" stroke="{YELLOW}" stroke-width="4" stroke-linejoin="round" d="M106 82 L101 52 L116 64 L128 44 L140 64 L155 52 L150 82 Z"/>'
             + dot((128, 70), 4.5, "#ED4245"),
    "PartyHat": f'<path fill="{PINK}" stroke="{PINK}" stroke-width="4" stroke-linejoin="round" d="M108 82 L128 34 L148 82 Z"/>'
                + dot((122, 66), 3.5, WHITE) + dot((134, 74), 3.5, WHITE) + dot((129, 54), 3, WHITE) + dot((128, 32), 7, YELLOW),
    "Halo": f'<ellipse fill="none" stroke="{YELLOW}" stroke-width="7" cx="128" cy="54" rx="26" ry="8"/>',
    "Bow": f'<path fill="{PINK}" stroke="{PINK}" stroke-width="4" stroke-linejoin="round" d="M128 68 L104 56 V82 Z M128 68 L152 56 V82 Z"/>'
           + dot((128, 68), 7, "#E0457B"),
    "Cherry": line("M118 70 C120 50 132 44 142 42 M140 66 C140 54 141 48 142 42", "#3DBB62", 4)
              + dot((116, 72), 10, "#ED4245") + dot((140, 70), 10, "#ED4245"),
}

SQUIRCLE_POWER = 5
SHAPES = ("Squircle", "Square", "Standalone")
SHAPE_TAGS = {"Squircle": "", "Square": "Sq", "Standalone": "St"}


def squircle_point(angle):
    """Returns the point of the tile's superellipse outline at angle, in radians clockwise from the right."""
    c, s = math.cos(angle), math.sin(angle)
    return (128 + 128 * math.copysign(abs(c) ** (2 / SQUIRCLE_POWER), c),
            128 + 128 * math.copysign(abs(s) ** (2 / SQUIRCLE_POWER), s))


def smooth(points, closed):
    """Returns cubic segments through the points (Catmull-Rom), starting after the first point."""
    count = len(points)
    parts = []
    for i in range(count if closed else count - 1):
        before = points[(i - 1) % count] if closed or i > 0 else points[i]
        start, end = points[i], points[(i + 1) % count]
        after = points[(i + 2) % count] if closed or i + 2 < count else end
        parts.append("C{:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}".format(
            start[0] + (end[0] - before[0]) / 6, start[1] + (end[1] - before[1]) / 6,
            end[0] - (after[0] - start[0]) / 6, end[1] - (after[1] - start[1]) / 6, end[0], end[1]))
    return " ".join(parts)


def tile_path(shape):
    """Returns the outline of the tile: Apple-style superellipse, or the full square for stores that mask icons."""
    if shape == "Standalone":
        return ""
    if shape == "Square":
        return "M0 0 H256 V256 H0 Z"
    points = [squircle_point(math.radians(step * 2.5)) for step in range(144)]
    return f"M{points[0][0]:.2f} {points[0][1]:.2f} {smooth(points, closed=True)} Z"


def water_path(shape, level, first_bump):
    """Returns a wave whose top sits at level and whose sides and bottom follow the tile; first_bump is its first swing."""
    if shape == "Standalone":
        bump = first_bump * 0.9
        return (f"M24 {level + 2} q20.8 {bump} 41.6 0 t41.6 0 t41.6 0 t41.6 0 t41.6 0 V226 "
                "A20 20 0 0 1 212 246 H44 A20 20 0 0 1 24 226 Z")
    if shape == "Square":
        return f"M0 {level} q25.6 {first_bump} 51.2 0 t51.2 0 t51.2 0 t51.2 0 t51.2 0 V256 H0 Z"
    start = math.asin(((level - 128) / 128) ** (SQUIRCLE_POWER / 2))
    edge = [squircle_point(start + (math.pi - 2 * start) * step / 60) for step in range(61)]
    left, step_width = edge[-1][0], (edge[0][0] - edge[-1][0]) / 5
    wave = f"q{step_width / 2:.2f} {first_bump} {step_width:.2f} 0" + f" t{step_width:.2f} 0" * 4
    return f"M{left:.2f} {level} {wave} {smooth(edge, closed=False)} Z"

DEFAULTS = {"palette": "Blue", "eyes": "Calm", "mouth": "Neutral", "item": "Sprout"}

EMOTIONS = [
    ("Calm", "Calm", "Neutral", "Sprout", "Blue"), ("Happy", "Happy", "Smile", "Flower", "Blue"),
    ("Joy", "Laugh", "Open", "Star", "Navy"), ("Love", "Love", "Smile", "Heart", "Pink"),
    ("Wink", "Wink", "Tongue", "Bird", "Blurple"), ("Sparkle", "Sparkle", "Open", "Crown", "Dark"),
    ("Surprised", "Surprised", "Gasp", "Mushroom", "Mint"), ("Deadpan", "Deadpan", "Neutral", "Orange", "Dark"),
    ("Suspicious", "SideEye", "Smirk", "Bird", "Dark"), ("Sad", "Sad", "Frown", "Sprout", "Sky"),
    ("Crying", "Crying", "Frown", None, "Navy"), ("Worried", "Worried", "Wavy", "Cherry", "Blurple"),
    ("Angry", "Angry", "Frown", None, "Red"), ("Dizzy", "Dizzy", "Wavy", "Star", "Blurple"),
    ("Asleep", "Asleep", "Neutral", "Halo", "Navy"), ("Party", "Starstruck", "Teeth", "PartyHat", "Pink"),
]

APP_PALETTE = "Dark"
APP_FACES = [
    ("calm", "Calm", "Neutral", "Halo"), ("happy", "Happy", "Smile", "Flower"),
    ("joy", "Laugh", "Open", "Star"), ("party", "Starstruck", "Teeth", "PartyHat"),
    ("wink", "Wink", "Tongue", "Bird"), ("sparkle", "Sparkle", "Open", "Crown"),
    ("love", "Love", "Smile", "Heart"), ("surprised", "Surprised", "Gasp", "Mushroom"),
    ("worried", "Worried", "Wavy", "Sprout"), ("sad", "Sad", "Frown", "Sprout"),
]


def group(name, content, shown=True):
    """Returns a named group, hidden unless shown."""
    hidden = "" if shown else ' display="none"'
    return f'<g id="{name}"{hidden}>{content}</g>\n'


def variants(prefix, table, chosen, only_chosen):
    """Returns one group per variant with only the chosen one visible; the others are left out when only_chosen."""
    return "".join(group(f"{prefix}{name}", body, name == chosen)
                   for name, body in table.items() if name == chosen or not only_chosen)


def drawing(palette, eyes, mouth, item, only_chosen, shape_shown="Squircle"):
    """Returns the layered drawing with the given parts visible; the master carries both tile shapes."""
    backgrounds, waters = "", ""
    for shape in SHAPES if not only_chosen else (shape_shown,):
        tag = SHAPE_TAGS[shape]
        tiles = {name: f'<path fill="{colours[0]}" d="{tile_path(shape)}"/>' if tile_path(shape) else "" for name, colours in PALETTES.items()}
        waves = {name: f'<path fill="{colours[1]}" d="{water_path(shape, 204, -16)}"/>'
                       f'<path fill="{colours[2]}" d="{water_path(shape, 230, 16)}"/>'
                 for name, colours in PALETTES.items()}
        backgrounds += group(f"Background_{shape}", variants(f"Tile{tag}_", tiles, palette, only_chosen), shape == shape_shown)
        waters += group(f"Water_{shape}", variants(f"Water{tag}_", waves, palette, only_chosen), shape == shape_shown)
    ears = (f'<ellipse id="Ear1" fill="{FUR}" cx="76" cy="86" rx="11" ry="12"/>'
            f'<circle id="Ear1_Inner" fill="{EAR_INNER}" cx="76" cy="87" r="5"/>'
            f'<ellipse id="Ear2" fill="{FUR}" cx="180" cy="86" rx="11" ry="12"/>'
            f'<circle id="Ear2_Inner" fill="{EAR_INNER}" cx="180" cy="87" r="5"/>')
    body = (f'<path id="Body_Fur" fill="{FUR}" d="M58 222 V128 A48 48 0 0 1 106 80 H150 A48 48 0 0 1 198 128 V222 Z"/>'
            + group("Body_Blush", f'<ellipse fill="{BLUSH}" cx="78" cy="146" rx="10" ry="6"/>'
                                  f'<ellipse fill="{BLUSH}" cx="178" cy="146" rx="10" ry="6"/>'))
    nose = (f'<path id="CapybaraNoseShade" fill="{MUZZLE}" d="M90 222 V162 A30 30 0 0 1 120 132 H136 A30 30 0 0 1 166 162 V222 Z"/>'
            + group("CapybaraNosePad", NOSE_PAD) + group("CapybaraMouth", variants("Mouth_", MOUTHS, mouth, only_chosen)))
    capybara = (group("CapybaraHeadItem", variants("Item_", HEAD_ITEMS, item, only_chosen))
                + group("CapybaraEars", ears) + group("CapybaraBody", body) + group("CapybaraNose", nose)
                + group("CapybaraEyes", variants("Eyes_", EYES, eyes, only_chosen)))
    return group("Background", backgrounds) + group("Capybara", capybara) + group("Water", waters)


def document(title, content, size=256):
    """Returns a complete SVG file."""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {size} {size}" width="{size}" height="{size}">\n'
            f'<title>{title}</title>\n{content}</svg>\n')


NOT_IN_APP = ("Crying", "Angry")
CHEERFUL_EYES = ("Calm", "Happy", "Open", "Sparkle", "Wink", "Laugh", "Love", "Starstruck")
CHEERFUL_MOUTHS = ("Neutral", "Smile", "Open", "Tongue", "Teeth", "Smirk")


def choices(table, cheerful=None):
    """Returns a parts.json list for table; "random" marks what a capybara made by chance may get."""
    return [{"id": name.lower(), "svg": body, "random": cheerful is None or name in cheerful}
            for name, body in table.items() if name not in NOT_IN_APP]


def write_app_parts(out_dir):
    """Writes parts.json into out_dir: every part as an SVG fragment on a square 256 tile."""
    palettes = [{"id": name.lower(), "tile": colours[0], "random": name != "Dark",
                 "water": f'<path fill="{colours[1]}" d="{water_path("Square", 204, -16)}"/>'
                          f'<path fill="{colours[2]}" d="{water_path("Square", 230, 16)}"/>'}
                for name, colours in PALETTES.items()]
    items = [{"id": "none", "svg": "", "random": True}] + choices(HEAD_ITEMS)
    body = (f'<ellipse fill="{FUR}" cx="76" cy="86" rx="11" ry="12"/><circle fill="{EAR_INNER}" cx="76" cy="87" r="5"/>'
            f'<ellipse fill="{FUR}" cx="180" cy="86" rx="11" ry="12"/><circle fill="{EAR_INNER}" cx="180" cy="87" r="5"/>'
            f'<path fill="{FUR}" d="M58 222 V128 A48 48 0 0 1 106 80 H150 A48 48 0 0 1 198 128 V222 Z"/>'
            f'<ellipse fill="{BLUSH}" cx="78" cy="146" rx="10" ry="6"/><ellipse fill="{BLUSH}" cx="178" cy="146" rx="10" ry="6"/>'
            f'<path fill="{MUZZLE}" d="M90 222 V162 A30 30 0 0 1 120 132 H136 A30 30 0 0 1 166 162 V222 Z"/>' + NOSE_PAD)
    parts = {"_note": "Written by Logo/tools/make_capybara_kit.py. Do not edit by hand.",
             "palettes": palettes, "items": items, "body": body,
             "mouths": choices(MOUTHS, CHEERFUL_MOUTHS), "eyes": choices(EYES, CHEERFUL_EYES)}
    pathlib.Path(out_dir, "parts.json").write_text(json.dumps(parts, indent=1) + "\n", encoding="utf-8")


def write_app_faces(out_dir):
    """Writes the faces the app shows into out_dir: no tile, the water as a pool of its own."""
    folder = pathlib.Path(out_dir)
    folder.mkdir(parents=True, exist_ok=True)
    for name, eyes, mouth, item in APP_FACES:
        flat = drawing(APP_PALETTE, eyes, mouth, item, only_chosen=True, shape_shown="Standalone")
        (folder / f"{name}.svg").write_text(document(f"GitEase capybara, {name}", flat), encoding="utf-8")


def main(out_dir, app_dir=None):
    """Writes the master file, the emotion files and the contact sheet into out_dir, and the app's faces into app_dir."""
    if app_dir:
        write_app_faces(app_dir)
        write_app_parts(app_dir)
    folder = pathlib.Path(out_dir)
    (folder / "emotions").mkdir(parents=True, exist_ok=True)
    master = drawing(DEFAULTS["palette"], DEFAULTS["eyes"], DEFAULTS["mouth"], DEFAULTS["item"], only_chosen=False)
    (folder / "gitease-capybara-master.svg").write_text(document("GitEase capybara master", master), encoding="utf-8")
    cells = []
    for index, (name, eyes, mouth, item, palette) in enumerate(EMOTIONS):
        flat = drawing(palette, eyes, mouth, item, only_chosen=True)
        (folder / "emotions" / f"capybara-{name.lower()}.svg").write_text(
            document(f"GitEase capybara, {name}", flat), encoding="utf-8")
        x, y = 40 + (index % 4) * 300, 40 + (index // 4) * 300
        cells.append(f'<g transform="translate({x} {y})">{flat.replace(" id=", " data-part=")}</g>')
    sheet = '<rect width="1236" height="1236" fill="#F7F7F4"/>\n' + "\n".join(cells) + "\n"
    (folder / "emotions-sheet.svg").write_text(document("GitEase capybara emotions", sheet, 1236), encoding="utf-8")


if __name__ == "__main__":
    main(*sys.argv[1:3])
