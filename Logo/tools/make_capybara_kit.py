"""Writes the GitEase capybara parts kit: a layered master SVG, one SVG per emotion and a contact sheet.

With a second folder it also writes the faces the app shows, without a tile, into that folder,
parts.json, from which the app draws a capybara of any colours, eyes, mouth and head item, and the
tutorial's capybaras into its tutorial/ folder, with their spec in docs/capybara_expressions.md."""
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


# ---- The tutorial's capybaras ------------------------------------------------------------------
# One face per tutorial step (resources/tutorial/tour.json), each with its own feeling and prop, on a
# tile of its own colour. The same table writes the SVGs the app shows (resources/mascot/tutorial/
# capybara_<step>.svg) and the spec docs/capybara_expressions.md, which describes each one in words
# for redrawing it by hand. Head and face only: nothing ever holds a prop; it floats, sits or is worn.

TUTORIAL_PALETTES = {
    "Lilac": ("#8E6CF0", "#5AAEF5", "#8CC8FA"),
    "Teal": ("#1E9E8F", "#7EC8F2", "#BFE6FB"),
    "Sun": ("#F5B841", "#4AA3EA", "#8FD3FF"),
    "Coral": ("#F27A5E", "#4AA3EA", "#8FD3FF"),
}
ALL_PALETTES = {**PALETTES, **TUTORIAL_PALETTES}


def raised_brows(c, s):
    """Returns brows lifted high and curved: curiosity, surprise."""
    return line(f"M{c[0] - 11} {c[1] - 17} q11 -9 22 0", width=6)


def flat_brows(c, s):
    """Returns low, straight brows tilted in: focus."""
    return line(f"M{c[0] + s * 11} {c[1] - 15} L{c[0] - s * 11} {c[1] - 12}", width=6)


TUTORIAL_EYES = {
    "Curious": both(lambda c, s: dot(c, 7) + raised_brows(c, s)),
    "Focus": both(lambda c, s: line(f"M{c[0] - 8} {c[1]} h16") + flat_brows(c, s)),
    "Peek": dot(LEFT_EYE, 7) + raised_brows(LEFT_EYE, -1),
    "WideBrows": both(lambda c, s: f'<circle fill="{WHITE}" stroke="{INK}" stroke-width="5" cx="{c[0]}" cy="{c[1]}" r="9"/>'
                      + dot(c, 3) + raised_brows(c, s)),
    "HappyBrows": both(lambda c, s: arc_up(c) + raised_brows(c, s)),
    "Proud": both(lambda c, s: arc_down(c) + line(f"M{c[0] - 10} {c[1] - 14} q10 -5 20 0", width=6)),
}
ALL_EYES = {**EYES, **TUTORIAL_EYES}

TUTORIAL_MOUTHS = {
    "Flat": CLEFT + line("M116 174 h24", width=6),
    "Grin": CLEFT + f'<path fill="{INK}" d="M108 170 H148 A20 14 0 0 1 108 170 Z"/>' + f'<rect fill="{WHITE}" x="118" y="170" width="20" height="6" rx="2"/>',
    "Hidden": "",
}
ALL_MOUTHS = {**MOUTHS, **TUTORIAL_MOUTHS}

BLUSH_STRONG = (f'<ellipse fill="{BLUSH}" cx="78" cy="148" rx="15" ry="9"/>'
                f'<ellipse fill="{BLUSH}" cx="178" cy="148" rx="15" ry="9"/>')
BLUSH_NONE = (f'<ellipse fill="{FUR}" cx="78" cy="146" rx="11" ry="7"/>'
              f'<ellipse fill="{FUR}" cx="178" cy="146" rx="11" ry="7"/>')


def sparkle(cx, cy, size, colour=YELLOW):
    """Returns a four-pointed sparkle."""
    s, t = size, size * 0.28
    return (f'<path fill="{colour}" d="M{cx} {cy - s} Q{cx + t} {cy - t} {cx + s} {cy} Q{cx + t} {cy + t} {cx} {cy + s} '
            f'Q{cx - t} {cy + t} {cx - s} {cy} Q{cx - t} {cy - t} {cx} {cy - s} Z"/>')


def note_glyph(x, y, colour=WHITE):
    """Returns a music note."""
    return dot((x, y), 7, colour) + line(f"M{x + 6} {y} V{y - 26} l12 5", colour, 4)


# Props: (svg, layer). "face" is drawn over the head and behind the water, "front" over everything.
PROPS = {
    "Headphones": (line("M60 104 C60 46 196 46 196 104", "#3A3F4B", 9)
                   + '<rect fill="#5865F2" x="54" y="80" width="22" height="38" rx="10"/>'
                   + '<rect fill="#5865F2" x="180" y="80" width="22" height="38" rx="10"/>', "face"),
    "Glasses": (f'<circle fill="none" stroke="{INK}" stroke-width="5" cx="87" cy="124" r="17"/>'
                f'<circle fill="none" stroke="{INK}" stroke-width="5" cx="169" cy="124" r="17"/>'
                + line("M104 122 q24 -8 48 0", INK, 5), "face"),
    "StickyNote": ('<rect fill="#FEE75C" x="108" y="34" width="44" height="44" rx="4" transform="rotate(-8 130 56)"/>'
                   + line("M116 50 h26 M116 60 h22 M116 70 h14", "#C9A227", 4), "face"),
    "EarTag": (line("M186 92 L200 116", INK, 3) + '<path fill="#FF9F43" d="M192 112 h20 l8 12 l-8 12 h-20 Z" transform="rotate(20 206 124)"/>'
               + dot((199, 118), 2.5, WHITE), "face"),
    "Clock": (f'<circle fill="{WHITE}" cx="214" cy="56" r="20"/>' + line("M214 56 V44 M214 56 l9 6", INK, 4), "front"),
    "Sparkles": (sparkle(40, 58, 12) + sparkle(218, 46, 10) + sparkle(210, 96, 7), "front"),
    "Box": ('<rect fill="#C98A4B" x="170" y="178" width="54" height="40" rx="4"/>'
            '<rect fill="#E0A866" x="168" y="172" width="58" height="12" rx="3"/>' + line("M197 172 V218", "#8F5A2B", 4), "face"),
    "Bottle": ('<g transform="rotate(-25 52 196)"><rect fill="#9AE6B4" x="38" y="176" width="28" height="44" rx="10"/>'
               '<rect fill="#C98A4B" x="45" y="166" width="14" height="12" rx="3"/>'
               f'<rect fill="{WHITE}" x="44" y="190" width="16" height="14" rx="2"/></g>', "face"),
    "Map": ('<path fill="#F3E3B5" d="M54 138 L96 132 L140 140 L200 132 V198 L140 206 L96 198 L54 204 Z"/>'
            + line("M96 132 V198 M140 140 V206", "#D9C38A", 3)
            + line("M70 186 q20 -24 42 -10 t44 -14", "#ED4245", 4) + line("M170 156 l10 10 m0 -10 l-10 10", "#ED4245", 4), "face"),
    "Sign": (f'<rect fill="{WHITE}" x="62" y="138" width="132" height="62" rx="8"/>'
             + line("M80 158 h96 M80 172 h76 M80 186 h56", "#B9C4FF", 6), "face"),
    "Book": ('<path fill="#5865F2" d="M58 140 Q92 130 128 144 Q164 130 198 140 V204 Q164 194 128 208 Q92 194 58 204 Z"/>'
             f'<path fill="{WHITE}" d="M66 144 Q96 136 124 148 V200 Q96 190 66 198 Z M132 148 Q160 136 190 144 V198 Q160 190 132 200 Z"/>',
             "face"),
    "Ruler": ('<rect fill="#FEE75C" x="66" y="164" width="124" height="16" rx="3" transform="rotate(-4 128 172)"/>'
              + line("M80 166 v6 M94 165 v8 M108 164 v6 M122 163 v8 M136 162 v6 M150 161 v8 M164 160 v6 M178 159 v8", "#8F5A2B", 2), "face"),
    "Pencil": ('<g transform="rotate(-12 128 172)"><rect fill="#FF9F43" x="74" y="165" width="96" height="14" rx="3"/>'
               '<path fill="#F3E3B5" d="M170 165 L188 172 L170 179 Z"/>' + dot((186, 172), 2.5) +
               '<rect fill="#FF8FC7" x="66" y="165" width="10" height="14" rx="3"/></g>', "face"),
    "Magnifier": (f'<circle fill="none" stroke="{INK}" stroke-width="6" cx="212" cy="58" r="16"/>'
                  f'<circle fill="{WHITE}" opacity="0.5" cx="212" cy="58" r="13"/>' + line("M224 70 L238 84", INK, 8), "front"),
    "Notes": (note_glyph(36, 64) + note_glyph(208, 52), "front"),
    "Cube": ('<path fill="#8EA1FF" d="M212 36 L232 46 L212 56 L192 46 Z"/><path fill="#5865F2" d="M192 46 L212 56 V78 L192 68 Z"/>'
             '<path fill="#4C6FFF" d="M232 46 L212 56 V78 L232 68 Z"/>', "front"),
    "Ball": (f'<circle fill="#4C6FFF" cx="212" cy="58" r="18"/><circle fill="{WHITE}" opacity="0.7" cx="205" cy="51" r="5"/>', "front"),
    "Wave": (line("M196 58 l4 -10 l6 22 l6 -30 l6 34 l6 -22 l4 10", WHITE, 4), "front"),
    "Picture": (f'<rect fill="{WHITE}" x="192" y="34" width="44" height="36" rx="4"/>'
                '<path fill="#3DBB62" d="M196 66 L210 50 L220 60 L226 54 L232 66 Z"/>' + dot((224, 44), 4, "#FF9F43"), "front"),
    "Nodes": (f'<rect fill="{WHITE}" x="190" y="30" width="18" height="14" rx="3"/><rect fill="{WHITE}" x="222" y="58" width="18" height="14" rx="3"/>'
              + line("M208 37 C218 37 212 65 222 65", "#2DD4BF", 3), "front"),
    "Swatch": ('<rect fill="#ED4245" x="196" y="34" width="14" height="36" rx="3"/><rect fill="#FEE75C" x="210" y="34" width="14" height="36" rx="3"/>'
               '<rect fill="#3FA9D6" x="224" y="34" width="14" height="36" rx="3"/>', "front"),
    "Branches": (line("M200 84 V36 M200 64 C200 52 224 54 224 40", WHITE, 5) + dot((200, 36), 6, "#5AAEF5")
                 + dot((224, 40), 6, "#FF8FC7") + dot((200, 84), 6, "#5AAEF5"), "front"),
    "Lock": ('<rect fill="#ED4245" x="198" y="50" width="32" height="26" rx="5"/>' + line("M204 52 V44 a10 10 0 0 1 20 0 V52", "#ED4245", 5), "front"),
    "Cloud": (f'<path fill="{WHITE}" d="M190 66 a12 12 0 0 1 4 -23 a16 16 0 0 1 30 -2 a11 11 0 0 1 8 25 Z"/>', "front"),
    "Arrows": (line("M196 48 a18 18 0 0 1 32 4 M232 64 a18 18 0 0 1 -32 -4", WHITE, 5)
               + '<path fill="#FFFFFF" d="M226 40 L236 54 L222 54 Z M202 72 L192 58 L206 58 Z"/>', "front"),
    "Flag": (line("M150 80 V30", "#8F5A2B", 4) + '<path fill="#ED4245" d="M152 30 L182 40 L152 50 Z"/>', "face"),
    "Lifebuoy": (f'<circle fill="none" stroke="{WHITE}" stroke-width="12" cx="206" cy="206" r="20"/>'
                 '<path fill="none" stroke="#ED4245" stroke-width="12" stroke-dasharray="15.7 15.7" d="M206 186 a20 20 0 1 1 0 40 a20 20 0 1 1 0 -40"/>',
                 "front"),
    "Pin": ('<circle fill="#ED4245" cx="212" cy="48" r="11"/>' + line("M212 58 V82", "#3A3F4B", 4), "front"),
    "Grid": ('<g fill="#FFFFFF"><rect x="194" y="32" width="16" height="16" rx="3"/><rect x="214" y="32" width="16" height="16" rx="3"/>'
             '<rect x="194" y="52" width="16" height="16" rx="3"/><rect x="214" y="52" width="16" height="16" rx="3"/></g>', "front"),
    "Folders": ('<path fill="#FEE75C" d="M190 42 h16 l5 6 h25 v26 h-46 Z"/>' + '<path fill="#F5C63A" d="M190 52 h46 v22 h-46 Z"/>', "front"),
    "Chart": (f'<rect fill="{WHITE}" x="194" y="56" width="9" height="20" rx="2"/><rect fill="{WHITE}" x="207" y="44" width="9" height="32" rx="2"/>'
              f'<rect fill="{WHITE}" x="220" y="34" width="9" height="42" rx="2"/>', "front"),
    "Trash": ('<rect fill="#C7CBD6" x="198" y="48" width="28" height="30" rx="4"/>' + line("M194 46 h36 M206 42 h12", "#C7CBD6", 5)
              + line("M206 56 v14 M218 56 v14", "#8C93A3", 3), "front"),
    "Rewind": (f'<path fill="{WHITE}" d="M228 40 V76 L210 58 Z M210 40 V76 L192 58 Z"/>', "front"),
    "Heart": (f'<path fill="{PINK}" transform="translate(212 52) scale(1.6)" d="{HEART}"/>', "front"),
    "Compass": (f'<circle fill="{WHITE}" cx="212" cy="56" r="20"/><path fill="#ED4245" d="M212 40 L218 56 L206 56 Z"/>'
                f'<path fill="#3A3F4B" d="M212 72 L218 56 L206 56 Z"/>', "front"),
    "Badge": (dot((212, 54), 18, "#FEE75C") + f'<polygon fill="#FF9F43" points="{star(212, 54, 11, 5)}"/>', "front"),
    "Rocket": ('<g transform="rotate(35 212 56)"><path fill="#FFFFFF" d="M212 30 C224 42 224 64 220 76 H204 C200 64 200 42 212 30 Z"/>'
               '<circle fill="#5AAEF5" cx="212" cy="50" r="5"/><path fill="#FF9F43" d="M206 76 L212 90 L218 76 Z"/></g>', "front"),
}

# (step id, step name, mood, palette, eyes, mouth, blush, head item or None, props, description of the prop and
#  its placement, visible face parts). The words are what docs/capybara_expressions.md says about each.
TUTORIAL_FACES = [
    ("welcome", "Welcome", "Warm, welcoming", "Blue", "Happy", "Smile", "normal", "Flower", ["Sparkles"],
     "a pink flower on the head, three small sparkles floating around", "on head", "full face"),
    ("practice", "Your practice project", "Excited", "Navy", "Starstruck", "Teeth", "strong", None, ["Box"],
     "a wooden crate bobbing in the water to the right, about half the head's width", "in water", "full face"),
    ("rail", "Your project's story", "Thoughtful", "Blurple", "Proud", "Neutral", "normal", None, ["Book"],
     "an open blue book floating in front of the lower face, covering the muzzle and mouth", "in front of face",
     "brows + eyes + ears"),
    ("allVersions", "Every version at once", "Amazed", "Navy", "WideBrows", "Gasp", "normal", None, ["Branches"],
     "two coloured lines splitting apart like branches, floating to the right", "floating right", "full face"),
    ("allVersionsLook", "Reading the picture", "Focused", "Dark", "Focus", "Hidden", "none", None, ["Map"],
     "a folded paper map floating in front of the lower face, with a red dotted path and an X", "in front of face",
     "brows + eyes + ears"),
    ("change", "Something changed", "Noticing", "Sky", "WideBrows", "Open", "normal", None, ["Sparkles"],
     "three small sparkles floating around the head, as if something just changed", "floating right", "full face"),
    ("viewerLook", "The Content Viewer", "Curious", "Sky", "Curious", "Open", "normal", None, ["Magnifier"],
     "a magnifying glass floating to the right", "floating right", "full face"),
    ("viewerPin", "Pin it", "Pleased", "Mint", "Wink", "Smile", "normal", None, ["Badge"],
     "a gold star badge floating to the right", "floating right", "full face"),
    ("viewerUnpin", "Unpin it", "Playful", "Sky", "Wink", "Smirk", "normal", None, ["Sparkles"],
     "three small sparkles floating around the head", "floating right", "full face"),
    ("viewerClose", "Close it", "Tidy", "Teal", "Happy", "Smile", "normal", None, ["Box"],
     "a wooden crate bobbing in the water to the right", "in water", "full face"),
    ("title", "Say what you did", "Concentrating", "Sun", "Focus", "Hidden", "normal", None, ["Pencil"],
     "an orange pencil held across the mouth in the teeth", "in mouth", "brows + eyes + ears"),
    ("save", "Save a snapshot", "Relieved", "Blue", "Happy", "Smile", "strong", None, ["Badge"],
     "a gold star badge floating to the right", "floating right", "full face"),
    ("noteOpen", "Leave a note", "Chatty", "Lilac", "Open", "Tongue", "normal", None, ["StickyNote"],
     "a yellow sticky note on top of the head", "on head", "full face"),
    ("noteWrite", "Write the note", "Concentrating", "Lilac", "Focus", "Hidden", "normal", None, ["Pencil"],
     "an orange pencil held across the mouth in the teeth", "in mouth", "brows + eyes + ears"),
    ("notePost", "Add it", "Pleased", "Mint", "Happy", "Smile", "normal", None, ["StickyNote"],
     "a yellow sticky note on top of the head", "on head", "full face"),
    ("versionOpen", "Versions", "Curious", "Navy", "Curious", "Neutral", "normal", None, ["Branches"],
     "two coloured lines branching apart, floating to the right", "floating right", "full face"),
    ("versionNew", "Start a new version", "Adventurous", "Teal", "Sparkle", "Teeth", "normal", "Sprout", ["Branches"],
     "a green sprout on the head and branching lines floating to the right", "on head", "full face"),
    ("versionName", "Name it", "Careful", "Sun", "Focus", "Hidden", "none", None, ["Sign"],
     "a white sign with three lines of writing floating in front of the lower face", "in front of face",
     "brows + eyes + ears"),
    ("versionCreate", "Start it", "Thrilled", "Pink", "Starstruck", "Teeth", "strong", "PartyHat", [],
     "a pink party hat on the head", "on head", "full face"),
    ("versionBack", "Back to main", "Content", "Blue", "Wink", "Smile", "normal", None, ["Compass"],
     "a small compass floating to the right", "floating right", "full face"),
    ("activityOpen", "Activity", "Curious", "Navy", "Curious", "Neutral", "normal", None, ["Magnifier"],
     "a magnifying glass floating to the right", "floating right", "full face"),
    ("activityLook", "Who did what", "Chatty", "Lilac", "Open", "Smile", "normal", None, ["Book"],
     "an open blue book floating in front of the lower face, covering the muzzle and mouth", "in front of face",
     "brows + eyes + ears"),
    ("timelineBack", "Back to the timeline", "Content", "Blue", "Wink", "Smile", "normal", None, ["Clock"],
     "a white clock floating to the right", "floating right", "full face"),
    ("putAside", "Put work aside", "Sneaky", "Mint", "Peek", "Hidden", "none", None, ["Box"],
     "a wooden crate floating in the water, the face behind a sign: only one eye peeks out", "in water",
     "one eye peeking"),
    ("bringBackOpen", "Find it again", "Searching", "Sky", "Curious", "Neutral", "normal", None, ["Magnifier"],
     "a magnifying glass floating to the right", "floating right", "full face"),
    ("bringBack", "Bring it back", "Glad", "Mint", "Laugh", "Open", "strong", None, ["Box", "Sparkles"],
     "a wooden crate in the water with sparkles above it", "in water", "full face"),
    ("discard", "Throw a change away", "Unbothered", "Dark", "Deadpan", "Flat", "none", None, ["Trash"],
     "a small grey bin floating to the right", "floating right", "full face"),
    ("goBack", "View an old snapshot", "Amazed", "Blurple", "WideBrows", "Gasp", "normal", None, ["Clock", "Sparkles"],
     "a white clock floating to the right with sparkles around it", "floating right", "full face"),
    ("returned", "Back to the newest", "Calm", "Teal", "Calm", "Smile", "normal", "Halo", ["Clock"],
     "a halo above the head and a clock floating to the right", "above", "full face"),
    ("rewind", "Rewind for real", "Determined", "Coral", "Proud", "Flat", "normal", None, ["Rewind"],
     "a white rewind symbol (two triangles pointing left) floating to the right", "floating right", "full face"),
    ("rewindUndo", "Undo is there", "Reassuring", "Blue", "Happy", "Smile", "normal", None, ["Lifebuoy"],
     "a red and white life ring floating in the water to the right", "in water", "full face"),
    ("online", "Sync", "Social", "Sky", "Open", "Smile", "normal", None, ["Arrows"],
     "two white arrows going round in a circle, floating to the right", "floating right", "full face"),
    ("sameFile", "Change Mert's line", "Mischievous", "Lilac", "SideEye", "Smirk", "normal", None, ["Pencil"],
     "an orange pencil held across the mouth in the teeth", "in mouth", "brows + eyes + ears"),
    ("sameFileKind", "Say what kind of change", "Choosy", "Teal", "Curious", "Smirk", "normal", None, ["Sign"],
     "a white sign with lines of writing floating in front of the lower face", "in front of face", "brows + eyes + ears"),
    ("sameFileSave", "Save it", "Relieved", "Sun", "Happy", "Smile", "strong", None, ["Badge"],
     "a gold star badge floating to the right", "floating right", "full face"),
    ("syncClash", "Sync again", "Bracing", "Red", "Surprised", "Wavy", "normal", None, ["Arrows"],
     "two white arrows going round in a circle, floating to the right", "floating right", "full face"),
    ("clashLook", "You both changed it", "Surprised", "Coral", "WideBrows", "Open", "normal", None, ["Arrows"],
     "two white arrows going round in a circle, floating to the right", "floating right", "full face"),
    ("decidePick", "Pick the file", "Pondering", "Navy", "Focus", "Hidden", "none", None, ["Sign"],
     "a white sign with lines of writing floating in front of the lower face", "in front of face", "brows + eyes + ears"),
    ("decideKeep", "Keep yours", "Proud", "Blue", "Proud", "Smile", "normal", None, ["Heart"],
     "a pink heart floating to the right", "floating right", "full face"),
    ("decideFinish", "Finish", "Triumphant", "Mint", "Sparkle", "Teeth", "strong", None, ["Badge"],
     "a gold star badge floating to the right", "floating right", "full face"),
    ("together", "That's working together", "Loving", "Pink", "Love", "Smile", "strong", None, ["Heart"],
     "a pink heart floating to the right", "floating right", "full face"),
    ("reserve", "Reserve a file", "Protective", "Navy", "Proud", "Neutral", "normal", None, ["Lock"],
     "a red padlock floating to the right", "floating right", "full face"),
    ("help", "Help", "Helpful", "Blue", "HappyBrows", "Smile", "normal", None, ["Lifebuoy"],
     "a red and white life ring floating in the water to the right", "in water", "full face"),
    ("finish", "You're ready", "Celebrating", "Pink", "Starstruck", "Teeth", "strong", "PartyHat", ["Sparkles", "Flag"],
     "a party hat, a small red flag on the head and sparkles all around", "on head", "full face"),
]

EYE_WORDS = {
    "Calm": "closed, resting curves", "Happy": "closed, smiling upward curves", "Open": "open round dots",
    "Sparkle": "big shining dots with white highlights", "Wink": "left eye an open dot, right eye a closed smiling curve",
    "Deadpan": "flat straight lines", "SideEye": "flat lids with the pupils looking to the side",
    "Laugh": "squeezed shut like > <", "Surprised": "wide white circles with small pupils",
    "Love": "pink hearts", "Starstruck": "dark dots with yellow stars in them", "Curious": "open round dots",
    "Focus": "short narrow squints", "Peek": "only the left eye shows, an open dot",
    "WideBrows": "wide white circles with small pupils", "HappyBrows": "closed, smiling upward curves",
    "Proud": "closed, resting curves",
}
BROW_WORDS = {"Curious": "raised and curved", "Focus": "low and straight, tilted in", "Peek": "the left one raised",
              "WideBrows": "raised high", "HappyBrows": "raised and curved", "Proud": "short, level and confident"}
MOUTH_WORDS = {
    "Neutral": "the short line below the nose only", "Smile": "a small smile", "Open": "an open happy mouth with a pink tongue",
    "Tongue": "a smile with a tongue poking out", "Teeth": "a smile showing two front teeth", "Smirk": "a lopsided smirk",
    "Wavy": "a wobbly wavy line", "Gasp": "a small round open \"o\"", "Flat": "a flat straight line",
    "Grin": "a wide grin", "Hidden": "hidden",
}
HEAD_ITEM_WORDS = {"Flower": "flower", "Sprout": "sprout", "Bird": "bird", "Crown": "crown", "PartyHat": "party hat", "Halo": "halo"}
SHARED_STYLE = """\
Each capybara is a 256 x 256 SVG drawn the way the app's other capybaras (the error and empty-screen
faces) are; Logo/tools/make_capybara_kit.py draws them all, these too:

- No tile and no background: transparent, so the capybara sits straight on the window.
- The capybara's head and face only, centred, rising out of a small pool of two wavy water layers with
  rounded bottom corners (x 24 to 232; the back wave's top at y 204, the front wave's at y 230).
- Flat vector style: no outlines, no gradients, no shadows.
- Head: tan fur #D9A066, a rounded block from y 80 to the water, 140 wide; a lighter muzzle #EDC597;
  small round ears #D9A066 with darker insides #B97C45 at the top corners.
- Eyes at (87, 124) and (169, 124) in dark brown #4A2E1F; pink blush cheeks #F4978E; a dark rounded nose
  pad #4A2E1F with a short line below it.
- Usually one small prop, in one of these places:
  - on the head: a hat, a sprout, a sticky note, a crown;
  - worn: headphones on the ears, glasses on the face, a tag hanging from an ear;
  - floating beside or above the head: a clock, a star, sparkles, a small symbol;
  - in the water: a floating box, a bottle, a life ring;
  - in front of the face, as if held without hands: a map, a book or a sign covers the lower face, and only
    the ears, brows and eyes (or only the ears and brows) show above it; nothing holds it, it floats;
  - in the mouth: a pencil or a ruler held in the teeth.

Rules:
- Head and face only. No hands, paws, arms or body, ever.
- When a prop covers part of the face, the parts that show (brows, eyes, ears) carry the feeling: raised
  brows for curiosity, squinted eyes for focus, one eye peeking round the edge for sneaky.
- The feeling comes from the face: eye shape (closed curves, open dots, sparkle, wide, wink, squint),
  brows, mouth (smile, open "o", flat line, grin) and how strong the blush is.
- Keep the pool of water, the head's shape and its proportions the same as the existing set.
- Every step has a face of its own that still reads at 48 px.
- Background and water colours change from step to step but stay in the existing palette family.
- Never sad, crying or angry: the tutorial is encouraging."""


def tutorial_drawing(palette, eyes, mouth, blush, item, props):
    """Returns a tutorial capybara the way the app's other faces are drawn: no tile, the water as a pool of its own."""
    colours = ALL_PALETTES[palette]
    tile = ""
    water = (f'<path fill="{colours[1]}" d="{water_path("Standalone", 204, -16)}"/>'
             f'<path fill="{colours[2]}" d="{water_path("Standalone", 230, 16)}"/>')
    ears = (f'<ellipse fill="{FUR}" cx="76" cy="86" rx="11" ry="12"/><circle fill="{EAR_INNER}" cx="76" cy="87" r="5"/>'
            f'<ellipse fill="{FUR}" cx="180" cy="86" rx="11" ry="12"/><circle fill="{EAR_INNER}" cx="180" cy="87" r="5"/>')
    head = f'<path fill="{FUR}" d="M58 222 V128 A48 48 0 0 1 106 80 H150 A48 48 0 0 1 198 128 V222 Z"/>'
    cheeks = {"none": "", "normal": f'<ellipse fill="{BLUSH}" cx="78" cy="146" rx="10" ry="6"/>'
                                    f'<ellipse fill="{BLUSH}" cx="178" cy="146" rx="10" ry="6"/>',
              "strong": BLUSH_STRONG}[blush]
    muzzle = f'<path fill="{MUZZLE}" d="M90 222 V162 A30 30 0 0 1 120 132 H136 A30 30 0 0 1 166 162 V222 Z"/>'
    nose = NOSE_PAD + ALL_MOUTHS[mouth]
    on_face = "".join(PROPS[name][0] for name in props if PROPS[name][1] == "face")
    in_front = "".join(PROPS[name][0] for name in props if PROPS[name][1] == "front")
    if eyes == "Peek":  # the rest of the face hides behind a sign, one eye peeking round its edge
        on_face += f'<rect fill="{WHITE}" x="104" y="96" width="98" height="104" rx="10"/>' + line("M118 120 h68 M118 136 h56 M118 152 h40", "#B9C4FF", 6)
    return (tile + (HEAD_ITEMS[item] if item else "") + ears + head + cheeks + muzzle + nose + ALL_EYES[eyes] + on_face
            + water + in_front)


def tutorial_entry(row):
    """Returns the Markdown entry of docs/capybara_expressions.md for one tutorial face."""
    step, name, mood, palette, eyes, mouth, blush, item, props, prop_words, placement, visible = row
    colours = ALL_PALETTES[palette]
    brows = BROW_WORDS.get(eyes, "none")
    on_head = f"a small {HEAD_ITEM_WORDS[item]} on the head, " if item and HEAD_ITEM_WORDS[item] not in prop_words else ""
    covered = "" if visible == "full face" else f" The prop covers part of the face, so only the {visible} show and carry the feeling."
    prompt = (f"A GitEase capybara, 256 x 256, on a transparent background with no tile: the capybara's head and face "
              f"centred and rising out of a small rounded pool of two layers of wavy water ({colours[2]} in front, {colours[1]} behind), flat vector, no "
              f"outlines or gradients, tan fur #D9A066, a lighter muzzle #EDC597, small round ears, dark brown #4A2E1F features. "
              f"Mood: {mood.lower()}. Eyes: {EYE_WORDS[eyes]}; brows: {brows}; mouth: {MOUTH_WORDS[mouth]}; blush: {blush}. "
              f"Prop: {on_head}{prop_words} ({placement}).{covered} Readable at 48 px. "
              "Head and face only, no hands, paws, or body; any prop in front of the face floats on its own.")
    return "\n".join([
        f"### {step}",
        f"- File name: capybara_{step}.svg",
        f"- Tutorial step: {name}",
        f"- Mood: {mood}",
        f"- Eyes: {EYE_WORDS[eyes]}",
        f"- Brows: {brows}",
        f"- Mouth: {MOUTH_WORDS[mouth]}",
        f"- Blush: {blush}",
        f"- Prop: {on_head}{prop_words}",
        f"- Prop placement: {placement}",
        f"- Visible face parts: {visible}",
        "- Background color: transparent",
        f"- Water colors: {colours[2]}, {colours[1]}",
        f"- Prompt: {prompt}",
        ""])


def write_tutorial_faces(app_dir, doc_path):
    """Writes one capybara per tutorial step into <app_dir>/tutorial/ and their spec into doc_path."""
    folder = pathlib.Path(app_dir, "tutorial")
    folder.mkdir(parents=True, exist_ok=True)
    for row in TUTORIAL_FACES:
        step, name, _mood, palette, eyes, mouth, blush, item, props = row[:9]
        flat = tutorial_drawing(palette, eyes, mouth, blush, item, props)
        (folder / f"capybara_{step}.svg").write_text(document(f"GitEase capybara, tutorial: {name}", flat), encoding="utf-8")
    text = ["# Capybara expressions for the tutorial", "",
            "One capybara per tutorial step (`resources/tutorial/tour.json`). `Logo/tools/make_capybara_kit.py` draws them from the "
            "table this file is written from, into `resources/mascot/tutorial/capybara_<step_id>.svg`; the app falls back to the "
            "step's kit face while a file is missing (`ui::tutorialMascot`). To redraw one by hand, give its Prompt to the "
            "logo designer skill and replace the file. Written by the kit; edit the table there, not this file.", "",
            f"{len(TUTORIAL_FACES)} expressions.", "", "## Shared style", "", SHARED_STYLE, "", "## Expressions", ""]
    text += [tutorial_entry(row) for row in TUTORIAL_FACES]
    pathlib.Path(doc_path).parent.mkdir(exist_ok=True)
    pathlib.Path(doc_path).write_text("\n".join(text), encoding="utf-8")


def main(out_dir, app_dir=None):
    """Writes the master file, the emotion files and the contact sheet into out_dir, and the app's faces into app_dir."""
    if app_dir:
        write_app_faces(app_dir)
        write_app_parts(app_dir)
        write_tutorial_faces(app_dir, pathlib.Path(__file__).resolve().parents[2] / "docs" / "capybara_expressions.md")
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
