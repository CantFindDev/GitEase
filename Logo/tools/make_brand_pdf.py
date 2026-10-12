"""Writes the GitEase brand guidelines as one HTML file of 1280 x 720 pages, ready for Chrome to print to PDF."""
import colorsys
import pathlib
import sys

import make_brand_kit as brand
import make_capybara_kit as kit

BLUE, WATER, WATER_LIGHT = kit.PALETTES["Blue"]
DARK, PANEL, INK, PAPER, OFF_WHITE = "#23262F", "#2D2F3B", "#1B1D24", "#FFFFFF", "#ECEFF8"
RED = "#E5484D"

CSS = """
@page { size: 1280px 720px; margin: 0; }
@font-face { font-family: Inter; font-weight: 400; src: url('FONTS/Inter-Regular.ttf'); }
@font-face { font-family: Inter; font-weight: 700; src: url('FONTS/Inter-Bold.ttf'); }
@font-face { font-family: Mono; src: url('FONTS/JetBrainsMono-Regular.ttf'); }
* { box-sizing: border-box; margin: 0; padding: 0; -webkit-print-color-adjust: exact; print-color-adjust: exact; }
body { font-family: Inter, 'Segoe UI', sans-serif; color: INK; }
.page { width: 1280px; height: 720px; position: relative; overflow: hidden; page-break-after: always; background: PAPER; }
.big { font-weight: 700; text-transform: uppercase; letter-spacing: -0.035em; line-height: 0.92; }
.full, .statement { width: 1280px; height: 720px; }
.full { display: flex; flex-direction: column; justify-content: flex-end; padding: 64px; color: PAPER; }
.full .number { font-size: 120px; color: INK; }
.full .big { font-size: 112px; }
.statement { display: flex; align-items: center; justify-content: center; text-align: center; padding: 96px; }
.statement .big { font-size: 92px; }
.crumb { position: absolute; top: 28px; left: 56px; font-size: 11px; font-weight: 700; letter-spacing: 0.08em; text-transform: uppercase; }
.foot { position: absolute; bottom: 22px; left: 56px; font-size: 10px; color: #9EA3AE; letter-spacing: 0.04em; }
.stripe { position: absolute; left: 0; top: 0; bottom: 0; width: 16px; background: BLUE; }
.left { position: absolute; left: 0; top: 0; bottom: 0; width: 456px; padding: 72px 44px 56px 56px; }
.left h2 { font-size: 30px; margin-bottom: 26px; }
.left h2 span { color: BLUE; display: block; }
.left p, .left li { font-size: 13.5px; line-height: 1.55; margin-bottom: 11px; }
.left ol, .left ul { padding-left: 18px; }
.left b { font-weight: 700; }
.right { position: absolute; left: 456px; right: 0; top: 0; bottom: 0; background: DARK; color: OFF_WHITE;
         display: flex; align-items: center; justify-content: center; padding: 44px; }
.right.light { background: #F1F2F6; color: INK; }
.right.blue { background: BLUE; }
.grid { display: grid; gap: 22px; align-items: center; justify-items: center; }
.cap { font-size: 11.5px; line-height: 1.45; color: #9EA3AE; margin-top: 10px; text-align: left; }
.light .cap { color: #5B5F6B; }
.cap b { color: OFF_WHITE; display: block; font-size: 12.5px; }
.light .cap b { color: INK; }
.card { background: PANEL; border-radius: 18px; padding: 22px; }
.light .card { background: PAPER; }
.chip { border-radius: 26px; display: flex; align-items: center; justify-content: center; text-align: center;
        font-weight: 700; text-transform: uppercase; letter-spacing: -0.02em; }
.wrong { position: relative; }
.wrong::after { content: ''; position: absolute; left: -4%; top: 50%; width: 108%; height: 3px; background: RED; transform: rotate(-45deg); }
.dont { color: #FC8F8F; font-weight: 700; font-size: 11px; letter-spacing: 0.06em; text-transform: uppercase; }
.do { color: #4ADE80; font-weight: 700; font-size: 11px; letter-spacing: 0.06em; text-transform: uppercase; }
table { border-collapse: collapse; width: 100%; font-size: 13px; }
td, th { text-align: left; padding: 9px 12px 9px 0; border-bottom: 1px solid #454956; vertical-align: top; }
.light td, .light th { border-color: #D9DBE3; }
th { font-size: 11px; text-transform: uppercase; letter-spacing: 0.06em; color: #9EA3AE; }
.mono { font-family: Mono, Consolas, monospace; }
.index { display: grid; grid-template-columns: repeat(5, 1fr); gap: 28px; position: absolute; left: 56px; right: 56px; bottom: 72px; }
.index h3 { font-size: 34px; color: BLUE; }
.index h4 { font-size: 11px; text-transform: uppercase; letter-spacing: 0.06em; margin: 6px 0 14px; }
.index div div { display: flex; justify-content: space-between; font-size: 12px; line-height: 1.75; }
"""


def colour_values(value):
    """Returns the RGB and HSL readouts of a hex colour."""
    red, green, blue = (int(value[i:i + 2], 16) for i in (1, 3, 5))
    hue, light, saturation = colorsys.rgb_to_hls(red / 255, green / 255, blue / 255)
    return f"{red}, {green}, {blue}", f"{hue * 360:.0f}, {saturation * 100:.0f}%, {light * 100:.0f}%"


def art(content, width, box="0 0 256 256", extra=""):
    """Returns an inline SVG of the given drawing, width pixels wide."""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}" style="width:{width}px;display:block;{extra}">'
            f'{content.replace(" id=", " data-part=")}</svg>')


def inner(text):
    """Returns the drawing inside a generated SVG file, with its view box."""
    box = text.split('viewBox="', 1)[1].split('"', 1)[0]
    return text.split("</title>", 1)[1].rsplit("</svg>", 1)[0], box


def face(eyes="Calm", mouth="Neutral", item="Sprout", palette="Blue", width=150, shape="Squircle"):
    """Returns one mascot face as an inline SVG."""
    box = "0 20 256 256" if shape == "Standalone" else "0 0 256 256"
    return art(kit.drawing(palette, eyes, mouth, item, only_chosen=True, shape_shown=shape), width, box)


class Book:
    """Collects pages and numbers them."""

    def __init__(self, files):
        self.pages = []
        self.files = files
        self.section = ""
        self.contents = []

    def file(self, name, width, extra=""):
        """Returns one generated logo file as an inline SVG."""
        content, box = inner(self.files[name])
        return art(content, width, box, extra)

    def add(self, html, style=""):
        """Appends one page."""
        number = len(self.pages) + 1
        self.pages.append(f'<section class="page" style="{style}">{html}<div class="foot">GitEase brand guidelines &nbsp; {number}</div></section>')

    def divider(self, number, title, entries):
        """Appends a section opener and records its entries for the index."""
        self.section = f"{number} {title.replace('<br>', ' ')}"
        self.contents.append((number, title.replace("<br>", " "), entries, len(self.pages) + 2))
        self.add(f'<div class="full" style="background:{BLUE}"><div class="big number">{number}</div><div class="big">{title}</div></div>')

    def statement(self, crumb, text, background, colour):
        """Appends a one-line statement page."""
        self.add(f'<div class="crumb" style="color:{colour}">{self.section} / {crumb}</div>'
                 f'<div class="statement" style="background:{background};color:{colour}"><div class="big">{text}</div></div>')

    def split(self, crumb, title, body, panel, tone=""):
        """Appends a page with text on the left and a panel on the right; title is 'accent|rest'."""
        accent, _, rest = title.partition("|")
        heading = f"<span>{accent}</span>{rest}" if rest else accent
        self.add(f'<div class="stripe"></div><div class="left"><div class="crumb" style="color:{BLUE}">{self.section} / {crumb}</div>'
                 f'<h2 class="big">{heading}</h2>{body}</div><div class="right {tone}">{panel}</div>')

    def html(self, fonts):
        """Returns the whole document."""
        css = CSS
        for name, value in (("FONTS", fonts), ("BLUE", BLUE), ("OFF_WHITE", OFF_WHITE), ("PANEL", PANEL), ("PAPER", PAPER),
                            ("DARK", DARK), ("INK", INK), ("RED", RED)):
            css = css.replace(name, value)
        return f'<!doctype html><html><head><meta charset="utf-8"><title>GitEase brand guidelines</title><style>{css}</style></head><body>{"".join(self.pages)}</body></html>'


def swatch(name, value, size=120, note=""):
    """Returns a squircle swatch with its colour values."""
    rgb, hsl = colour_values(value)
    edge = ' stroke="#5B5F6B" stroke-width="2"' if value.upper() in (DARK.upper(), INK.upper()) else ""
    return (f'<div>{art(f"<path fill=&quot;{value}&quot;{edge} d=&quot;{kit.tile_path("Squircle")}&quot;/>".replace("&quot;", chr(34)), size, "-2 -2 260 260")}'
            f'<div class="cap"><b>{name}</b><span class="mono">HEX {value}<br>RGB {rgb}<br>HSL {hsl}</span>{"<br>" + note if note else ""}</div></div>')


def paragraphs(*texts):
    """Returns body paragraphs."""
    return "".join(f"<p>{text}</p>" for text in texts)


def numbered(*items):
    """Returns a numbered list of 'Title: text' items."""
    return "<ol>" + "".join(f"<li><b>{item.split(': ', 1)[0]}</b><br>{item.split(': ', 1)[1]}</li>" for item in items) + "</ol>"


def captioned(items, columns, gap=22):
    """Returns a grid of (drawing, title, note) cells."""
    cells = "".join(f'<div>{drawing}<div class="cap"><b>{title}</b>{note}</div></div>' for drawing, title, note in items)
    return f'<div class="grid" style="grid-template-columns:repeat({columns},auto);gap:{gap}px;align-items:start">{cells}</div>'


def introduction(book):
    """Adds the cover, the index placeholder and section 01."""
    book.add(f'<div class="full" style="background:{BLUE}"><div style="position:absolute;right:64px;top:56px">{face(width=230, shape="Standalone")}</div>'
             f'<div style="position:absolute;right:64px;top:36px;font-size:11px;font-weight:700;letter-spacing:.08em">VERSION 1.0</div>'
             f'<div class="big">Brand<br>guidelines</div></div>')
    book.add(f'<div class="full" style="background:{BLUE};justify-content:flex-start"><div class="crumb">Brand guidelines</div>'
             f'<div class="big" style="font-size:76px;margin-top:40px;max-width:900px">Welcome. Take it easy. This is how GitEase looks and sounds.</div>'
             f'<p style="max-width:430px;font-size:14px;line-height:1.6;margin-top:36px">This guide walks through the basic parts of the GitEase identity and how they fit together. '
             f'Following it keeps GitEase calm, friendly and recognisable wherever people meet it.</p></div>')
    book.add("INDEX")
    book.divider("01", "Introduction", [("What is GitEase?", 0), ("Mission", 1), ("Vision", 2), ("Positioning", 3),
                                        ("Tone of voice", 4), ("Plain words", 6), ("Messaging", 7)])
    book.add(f'<div class="crumb" style="color:{PAPER}">{book.section} / What is GitEase</div>'
             f'<div class="statement" style="background:{BLUE};color:{PAPER};flex-direction:column">'
             f'<div class="big">What is<br>GitEase?</div><p style="max-width:520px;font-size:15px;line-height:1.6;margin-top:34px">'
             f'GitEase keeps every version of your work, for people who never wanted to learn Git: artists, designers, writers. '
             f'It is simple, hard to break, and it never loses anything.</p></div>')
    book.statement("Mission", "Make keeping<br>your work safe<br>feel like nothing.", "#FEE75C", BLUE)
    book.statement("Vision", "Nobody loses<br>work because<br>the tool was hard.", "#F78FB3", PAPER)
    book.statement("Positioning", "Calmly simple.", "#7FD8A6", BLUE)
    chips = "".join(f'<div class="chip" style="width:250px;height:250px;background:{BLUE};font-size:30px;color:{PAPER}">{word}</div>'
                    for word in ("Calm", "Plain", "Safe", "Kind"))
    book.split("Tone of voice", "Brand values|&amp; tone of voice",
               paragraphs("People come to GitEase a little nervous. Version control has a reputation. Everything we write should lower their shoulders.",
                          "<b>Calm</b><br>Nothing is urgent and nothing shouts. No exclamation marks, no red unless work is truly at stake.",
                          "<b>Plain</b><br>Everyday words. We say snapshot, not commit. If a sentence needs a glossary, it is the wrong sentence.",
                          "<b>Safe</b><br>We say what will happen before it happens, and how to undo it afterwards.",
                          "<b>Kind</b><br>A mistake is never the person's fault. We explain, we never blame, and we never joke at someone's expense."),
               f'<div class="grid" style="grid-template-columns:auto auto">{chips}</div>')
    book.split("Tone of voice", "How we|sound",
               paragraphs("Write the way a patient friend would explain it across a desk.",
                          "Say what the button does on the button. Say what was kept when something goes wrong.",
                          "Short sentences. One idea each. The person is in the middle of their own work, not ours."),
               '<div style="width:100%"><table><tr><th>Instead of</th><th>We say</th></tr>'
               '<tr><td>Commit failed: merge conflict in HEAD</td><td>You and someone else changed the same file.</td></tr>'
               '<tr><td>Are you sure? This cannot be undone!</td><td>This removes the put-aside copy. Your saved snapshots stay.</td></tr>'
               '<tr><td>Push rejected (non-fast-forward)</td><td>Someone saved online before you. Sync to get their work first.</td></tr>'
               '<tr><td>Oops! Something went wrong :(</td><td>The upload stopped. Nothing was lost. (GE-408)</td></tr>'
               '<tr><td>Detached HEAD state</td><td>You went back to an old snapshot.</td></tr></table></div>')
    book.split("Plain words", "Plain|words",
               paragraphs("GitEase has its own vocabulary. Git's words appear only in Advanced mode, in the \"Original Git words\" overlay.",
                          "Use the words on the right everywhere else: in the app, on the website, in support replies and in release notes."),
               '<div style="width:100%"><table><tr><th>Git says</th><th>GitEase says</th></tr>'
               '<tr><td class="mono">commit</td><td>snapshot</td></tr><tr><td class="mono">branch</td><td>version</td></tr>'
               '<tr><td class="mono">working tree</td><td>changed files</td></tr><tr><td class="mono">stash</td><td>put aside</td></tr>'
               '<tr><td class="mono">fetch / pull / push</td><td>Sync</td></tr><tr><td class="mono">conflict</td><td>you and someone else changed the same file</td></tr>'
               '<tr><td class="mono">detached HEAD</td><td>you went back to an old snapshot</td></tr><tr><td class="mono">LFS</td><td>big files</td></tr></table></div>')
    rows = "".join(f'<div class="card" style="display:grid;grid-template-columns:150px 1fr 300px;gap:20px;align-items:center;width:730px">'
                   f'<div class="dont" style="color:#9EA3AE">{kind}</div><div style="font-size:12.5px;line-height:1.5">{note}</div>'
                   f'<div class="chip" style="background:{colour};color:{ink};font-size:17px;padding:20px;border-radius:16px">{line}</div></div>'
                   for kind, note, line, colour, ink in (
                       ("That easy feeling", "The big line. Calm, a little dry, never clever at the reader's expense.", "Save. Breathe out.", BLUE, PAPER),
                       ("Nothing lost", "The promise, said plainly. Use it wherever people worry.", "Nothing is ever lost.", "#FEE75C", INK),
                       ("What it does", "One feature, one plain benefit, no Git words.", "Go back to any day you like.", "#7FD8A6", INK)))
    book.split("Messaging", "Messaging|variations",
               paragraphs("Our messaging comes in three kinds. Each one is short enough to read while doing something else.",
                          "<b>That easy feeling</b> sets the mood. <b>Nothing lost</b> makes the promise. <b>What it does</b> names one thing GitEase does for you."),
               f'<div class="grid" style="gap:16px">{rows}</div>')


def logo_section(book):
    """Adds section 02: logo, symbol, wordmark and mascot."""
    book.divider("02", "Logo<br>symbol<br>wordmark<br>mascot", [("The logo", 0), ("The symbol", 1), ("Tile shape", 2), ("Standalone logo", 3),
                                                              ("Clear space", 4), ("Sizes", 5), ("Versions", 6), ("Expressions", 7),
                                                              ("Head items", 8), ("Mascot rules", 9), ("Placement", 10), ("Partners", 11),
                                                              ("Backgrounds", 12), ("Misuse", 13)])
    book.split("The logo", "The logo",
               numbered("The GitEase logo: The symbol and the wordmark together. Use it whole wherever there is room. Never redraw it, retype it or rearrange it.",
                        "The symbol: A capybara floating in calm water with a sprout on its head, inside a blue tile. It can stand alone once people know the name.",
                        "The wordmark: \"GitEase\" set in Inter Bold and outlined, so it needs no font. Use it alone only where the symbol is already nearby.")
               + paragraphs("<b>Who is the capybara?</b><br>The calmest animal there is. It floats, it is never in a hurry, and other animals sit on it. That is the feeling of using GitEase."),
               f'<div class="grid" style="gap:40px;justify-items:start">{book.file("lockup/gitease-lockup-horizontal-on-dark.svg", 560)}'
               f'<div style="display:flex;gap:56px;align-items:center">{book.file("logo/gitease-logo.svg", 130)}{book.file("wordmark/gitease-wordmark-light.svg", 300)}</div></div>')
    parts = [(face(width=120), "Tile", "Blue squircle"), (face(width=120, shape="Standalone"), "Capybara", "Head, ears, light muzzle"),
             (art(kit.HEAD_ITEMS["Sprout"], 120, "68 14 120 90"), "Sprout", "One thing on its head"),
             (art(f'<path fill="{WATER}" d="{kit.water_path("Standalone", 204, -16)}"/><path fill="{WATER_LIGHT}" d="{kit.water_path("Standalone", 230, 16)}"/>', 150, "14 180 228 76"), "Water", "Two waves, always")]
    book.split("The symbol", "The|symbol",
               paragraphs("The symbol is built from four parts. They always appear together in the logo.",
                          "<b>Tile</b> holds everything and gives the symbol its shape at small sizes.",
                          "<b>Capybara</b> faces you, eyes closed, at ease. The light patch around the nose is what makes it this capybara.",
                          "<b>Sprout</b> is the one thing on its head: something small that is growing.",
                          "<b>Water</b> is two waves. The capybara is always in it; we never show the rest of its body."),
               captioned(parts, 2, 44))
    compare = (f'<path d="{kit.tile_path("Squircle")}" fill="none" stroke="{WATER}" stroke-width="3"/>'
               f'<rect width="256" height="256" rx="56" fill="none" stroke="{RED}" stroke-width="2" stroke-dasharray="6 6"/>')
    book.split("Tile shape", "The tile|is a squircle",
               paragraphs("The tile is a superellipse with exponent 5: its sides curve gently into the corners, with no point where a straight edge suddenly becomes an arc.",
                          "It is <b>never</b> a rectangle with plain rounded corners (dashed red). The difference is small and people feel it.",
                          "<b>Square version</b><br>Some systems cut the corners themselves: iOS, macOS, Android, some stores. Give those the full square file and let them mask it. A squircle handed to them gets cut twice."),
               captioned([(art(compare, 250, "-6 -6 268 268"), "Squircle, not rounded square", "Blue: ours. Dashed: wrong."),
                          (book.file("logo/gitease-logo-square.svg", 250), "Square file", "For platforms that mask icons")], 2, 40))
    book.split("Standalone logo", "Standalone|logo",
               paragraphs("The standalone logo has no tile. The water becomes a small pool of its own, so the capybara still floats in something.",
                          "Use it where a tile would feel like a box inside a box: on illustrations, stickers, the splash screen, coloured cards and merchandise.",
                          "It needs a calm background. It is not an app icon: icons always use the tile."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:36px">'
               f'<div class="chip" style="width:330px;height:330px;background:#F1F2F6">{face(width=250, shape="Standalone")}</div>'
               f'<div class="grid" style="gap:18px"><div class="chip" style="width:156px;height:156px;background:#FEE75C">{face(width=118, shape="Standalone")}</div>'
               f'<div class="chip" style="width:156px;height:156px;background:{PANEL}">{face(width=118, shape="Standalone")}</div></div></div>')
    space = (f'<rect x="-64" y="-64" width="384" height="384" fill="none" stroke="{WATER}" stroke-width="1.5" stroke-dasharray="6 5"/>'
             f'{kit.drawing("Blue", "Calm", "Neutral", "Sprout", only_chosen=True)}'
             f'<path d="M0 -64 V0 M256 -64 V0 M-64 0 H0 M-64 256 H0" stroke="{WATER}" stroke-width="1.5"/>'
             f'<text x="-40" y="-26" fill="{OFF_WHITE}" font-size="18" font-family="Inter" font-weight="700">x</text>'
             f'<text x="120" y="-26" fill="{OFF_WHITE}" font-size="18" font-family="Inter" font-weight="700">4x</text>')
    book.split("Clear space", "Logo|clear space",
               numbered("Find x: Take a quarter of the tile's width. That is x.", "Draw the zone: Keep x free on all four sides of the logo or lockup.",
                        "Keep it empty: No text, no edge, no other logo inside the zone. It grows and shrinks with the logo.")
               + paragraphs("For the standalone logo, x is a quarter of the width of the water."),
               art(space, 420, "-80 -80 416 416"))
    sizes = "".join(f'<div style="text-align:center">{book.file("logo/gitease-logo.svg" if size >= 48 else "logo/gitease-logo-small.svg", size)}'
                    f'<div class="cap" style="text-align:center">{size} px</div></div>' for size in (128, 64, 48, 32, 24, 16))
    book.split("Sizes", "Minimum|sizes",
               paragraphs("Under 48 px the logo switches to the <b>small cut</b>: a bigger face, no blush, one wave. It is drawn to stay readable on a taskbar.")
               + '<table><tr><th>Version</th><th>Screen</th><th>Print</th></tr><tr><td>Primary logo</td><td>48 px</td><td>12 mm</td></tr>'
                 '<tr><td>Small cut</td><td>16 px</td><td>5 mm</td></tr><tr><td>Horizontal lockup</td><td>120 px wide</td><td>30 mm</td></tr>'
                 '<tr><td>Stacked lockup</td><td>96 px wide</td><td>24 mm</td></tr></table>',
               f'<div class="grid" style="gap:44px"><div style="display:flex;gap:30px;align-items:flex-end">{sizes}</div>'
               f'{captioned([(book.file("logo/gitease-logo.svg", 150), "Primary", "48 px and up"), (book.file("logo/gitease-logo-small.svg", 150), "Small cut", "16 to 47 px")], 2, 60)}</div>')
    versions = [(book.file("logo/gitease-logo.svg", 132), "Primary", "The default, everywhere"), (book.file("logo/gitease-logo-standalone.svg", 132), "Standalone", "No tile, on calm backgrounds"),
                (book.file("logo/gitease-logo-square.svg", 132), "Square", "For platforms that mask"), (book.file("logo/gitease-logo-small.svg", 132), "Small cut", "Under 48 px"),
                (book.file("logo/gitease-logo-black.svg", 132), "Black", "One colour, light backgrounds"), (book.file("logo/gitease-logo-white.svg", 132), "White", "One colour, dark backgrounds")]
    book.split("Versions", "Logo|versions",
               paragraphs("Six versions cover every case. Pick by where the logo will sit, never by taste.",
                          "The black and white versions are for one-colour printing, stamps and engraving. On screen, use colour."),
               captioned(versions, 3, 34))
    faces = "".join(face(eyes, mouth, item, "Blue", 104) for _, eyes, mouth, item, _ in kit.EMOTIONS)
    book.split("Expressions", "The mascot:|expressions",
               paragraphs("The capybara in the logo is always calm. As the mascot, it can feel things.",
                          "It changes with very little: the eyes, the mouth, and sometimes what is on its head. Sixteen faces are ready-made; more can be built from the parts in the Illustrator file.",
                          "The calm face is the logo. Every other face is the mascot reacting to something."),
               f'<div class="grid" style="grid-template-columns:repeat(4,auto);gap:16px">{faces}</div>')
    items = "".join(f'<div style="text-align:center">{face(item=item, palette="Dark", width=112)}<div class="cap" style="text-align:center">{item}</div></div>' for item in kit.HEAD_ITEMS)
    book.split("Head items", "Things on|its head",
               paragraphs("Real capybaras end up with things sitting on them. Ours too.",
                          "The <b>sprout</b> belongs to the logo. The other eleven are for the mascot: a party hat for a release, a halo when everything is saved, a bird just because.",
                          "One thing at a time. Never stack two."),
               f'<div class="grid" style="grid-template-columns:repeat(4,auto);gap:14px 20px">{items}</div>')
    usage = "".join(f"<tr><td>{names}</td><td>{when}</td></tr>" for names, when in (
        ("Calm", "The logo. Nothing to do, everything saved"), ("Happy, Joy, Party", "It worked: saved, synced, first project"),
        ("Wink, Sparkle, Love", "Tips, welcome screens, thank-you notes"), ("Surprised", "Unexpected but harmless"),
        ("Worried, Suspicious", "A warning to read before going on"), ("Sad", "Could not be done, nothing was lost"),
        ("Dizzy", "A clash that needs a decision"), ("Asleep", "Waiting, offline, paused"), ("Deadpan, Crying, Angry", "Stickers and community art only")))
    book.split("Mascot rules", "Mascot|rules",
               "<ul><li><b>Never Crying or Angry inside the app.</b> GitEase promises nothing is lost; a crying mascot says the opposite.</li>"
               "<li>Fur, muzzle, ink and blush never change colour.</li><li>The light muzzle always stays.</li><li>The line under the nose always reaches the mouth.</li>"
               "<li>Always in water. No body, no arms, no dry land.</li><li>Faces are built from the master file, never redrawn or generated.</li></ul>",
               f'<div style="width:100%"><table><tr><th>Face</th><th>Use it when</th></tr>{usage}</table></div>')
    def frame(width, height, logo_style, name):
        return (f'<div><div style="width:{width}px;height:{height}px;border:1.5px solid {WATER};border-radius:6px;position:relative;background:{PANEL}">'
                f'<div style="position:absolute;{logo_style}">{book.file("logo/gitease-logo.svg", 34)}</div></div><div class="cap">{name}</div></div>')
    book.split("Placement", "Placement|logo",
               numbered("Portrait: Centre the logo at the bottom of the layout.", "Square: Bottom left, one clear space from each edge.",
                        "Landscape: Bottom right when there is a picture and text; the picture leads.",
                        "Extra wide: At the right, centred top to bottom.")
               + paragraphs("One logo per layout. If the name already appears large in the headline, use the symbol alone."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:30px;align-items:end">{frame(170, 250, "left:68px;bottom:16px", "1 Portrait")}'
               f'{frame(250, 250, "left:16px;bottom:16px", "2 Square")}{frame(330, 190, "right:16px;bottom:16px", "3 Landscape")}{frame(330, 90, "right:18px;top:28px", "4 Extra wide")}</div>')
    partner = (f'<div style="display:flex;align-items:center;gap:0">{book.file("lockup/gitease-lockup-horizontal-on-dark.svg", 300)}'
               f'<div style="width:1.5px;height:96px;background:{OFF_WHITE};margin:0 38px"></div>'
               f'<div class="chip" style="width:230px;height:96px;border:1.5px dashed #9EA3AE;border-radius:12px;font-size:13px;color:#9EA3AE">Partner logo</div></div>')
    book.split("Partners", "Placement|partners",
               paragraphs("When GitEase appears beside another logo, separate the two with a thin line and one clear space on each side.",
                          "Both logos get the same visual height. Ours goes first when we are the host, second when we are the guest.",
                          "Never merge the two, tint ours in the partner's colour, or put the partner's mark on the capybara's head."),
               partner)
    grounds = "".join(f'<div class="chip" style="width:200px;height:150px;background:{colour};border-radius:14px">{book.file(name, 96)}</div>'
                      for colour, name in ((PAPER, "logo/gitease-logo.svg"), ("#F1F2F6", "logo/gitease-logo.svg"), (DARK, "logo/gitease-logo.svg"),
                                           ("#000000", "logo/gitease-logo.svg"), ("#FEE75C", "logo/gitease-logo-standalone.svg"), ("#F78FB3", "logo/gitease-logo-white.svg")))
    book.split("Backgrounds", "Usage|backgrounds",
               paragraphs("The logo sits best on white, off-white, the app's dark and black.",
                          "On a strong colour, use the standalone logo or the white version.",
                          "Avoid blues close to the tile and tans close to the fur: the logo sinks into them. On a photo, find a calm area or use the black or white version."),
               f'<div class="grid" style="grid-template-columns:repeat(3,auto);gap:18px">{grounds}</div>', "light")
    wrongs = [(book.file("logo/gitease-logo.svg", 120, "transform:scale(1.25,0.75)"), "Don't stretch or squash"),
              (book.file("logo/gitease-logo.svg", 120, "transform:rotate(-18deg)"), "Don't tilt or rotate"),
              (face(palette="Pink", width=120), "Don't recolour the logo tile"),
              (book.file("logo/gitease-logo.svg", 120, "filter:drop-shadow(0 10px 10px #000)"), "Don't add shadows or effects"),
              (book.file("logo/gitease-logo-square.svg", 120, "border-radius:50%"), "Don't change the tile's shape"),
              (face("Crying", "Frown", None, "Blue", 120), "Don't use a mascot face as the logo"),
              (f'<div style="background:{BLUE};padding:14px">{book.file("logo/gitease-logo.svg", 92)}</div>', "Don't place it where it sinks in"),
              (f'<div style="display:flex;align-items:center;gap:6px;font-weight:700;font-size:22px">{book.file("logo/gitease-logo.svg", 56)}Git Ease</div>', "Don't retype or respace the name")]
    cells = "".join(f'<div><div class="wrong" style="width:150px;height:150px;display:flex;align-items:center;justify-content:center">{drawing}</div>'
                    f'<div class="dont" style="margin-top:8px">Don\'t</div><div class="cap" style="margin-top:2px">{note[6:]}</div></div>' for drawing, note in wrongs)
    book.split("Misuse", "Logo|misuse",
               paragraphs("The logo is finished. Please leave it as it is.", "If none of the versions fits what you are making, ask before changing one."),
               f'<div class="grid" style="grid-template-columns:repeat(4,150px);gap:26px 28px;align-items:start">{cells}</div>')


def colour_section(book):
    """Adds section 03: brand colours."""
    book.divider("03", "Brand<br>colours", [("GitEase blue", 0), ("Logo palette", 1), ("Mascot colour sets", 2), ("Pairings", 3),
                                            ("Pairings to avoid", 4), ("Interface colours", 5)])
    rgb, hsl = colour_values(BLUE)
    book.split("GitEase blue", "GitEase|blue",
               paragraphs("Blue is the colour people will learn to connect with GitEase. It is the tile of the logo and the accent colour of the app: the same value in both.",
                          "Use it for the one thing on a page that matters most. If everything is blue, nothing is."),
               f'<div style="position:relative">{art(f"<path fill=&quot;{BLUE}&quot; d=&quot;{kit.tile_path("Squircle")}&quot;/>".replace("&quot;", chr(34)), 470)}'
               f'<div class="mono" style="position:absolute;left:40px;bottom:40px;font-size:12px;line-height:1.6;color:{PAPER}"><b style="font-family:Inter;font-size:15px">GitEase blue</b><br>HEX {BLUE}<br>RGB {rgb}<br>HSL {hsl}</div></div>')
    palette = [("Tile blue", BLUE), ("Water", WATER), ("Water light", WATER_LIGHT), ("Fur", kit.FUR), ("Muzzle", kit.MUZZLE),
               ("Ear", kit.EAR_INNER), ("Ink", kit.INK), ("Blush", kit.BLUSH), ("Leaf", "#3DBB62"), ("Leaf light", "#6EE08A")]
    book.split("Logo palette", "Logo|colour palette",
               paragraphs("Ten colours make the logo. The three blues carry the brand; the warm tans are the capybara and never appear anywhere else.",
                          "Print values (CMYK, Pantone) are not set yet. Before the first print job, have the printer proof these colours and record the agreed values here."),
               f'<div class="grid" style="grid-template-columns:repeat(5,auto);gap:22px 20px;align-items:start">{"".join(swatch(name, value, 104) for name, value in palette)}</div>')
    sets = "".join(f'<div style="text-align:center">{face(palette=name, width=128)}<div class="cap" style="text-align:center"><b style="text-align:center">{name}</b>'
                   f'<span class="mono">{colours[0]}</span></div></div>' for name, colours in kit.PALETTES.items())
    book.split("Mascot colour sets", "Mascot|colour sets",
               paragraphs("The mascot has eight colour sets. Each one is a tile colour with two matching waves.",
                          "<b>Blue is the logo.</b> The other seven are for the mascot only: stickers, seasonal art, moods inside the app.",
                          "Always change the tile and the water together. The capybara itself never changes colour."),
               f'<div class="grid" style="grid-template-columns:repeat(4,auto);gap:20px 22px">{sets}</div>')
    def pair(back, front, wrong=False):
        mark = "wrong" if wrong else ""
        return (f'<div class="{mark}" style="position:relative;width:150px;height:130px">{art(f"<path fill=&quot;{back}&quot; d=&quot;{kit.tile_path("Squircle")}&quot;/>".replace("&quot;", chr(34)), 104, extra="position:absolute;left:0;top:0")}'
                f'{art(f"<path fill=&quot;{front}&quot; d=&quot;{kit.tile_path("Squircle")}&quot;/>".replace("&quot;", chr(34)), 104, extra="position:absolute;left:40px;top:24px")}</div>')
    good = "".join(f'<div>{pair(back, front)}<div class="cap">{name}</div></div>' for back, front, name in (
        (BLUE, PAPER, "Blue + white"), (BLUE, WATER_LIGHT, "Blue + water light"), (DARK, BLUE, "Dark + blue"),
        (DARK, OFF_WHITE, "Dark + off-white"), (BLUE, "#FEE75C", "Blue + yellow"), (PAPER, INK, "White + ink")))
    book.split("Pairings", "Usage|suggested pairings",
               paragraphs("These pairs work with text on top and give enough contrast to read comfortably.",
                          "Blue with white is the default. Dark with blue is the app. Yellow is for the rare thing that should really be noticed."),
               f'<div class="grid" style="grid-template-columns:repeat(3,auto);gap:26px 34px">{good}</div>', "light")
    bad = "".join(f'<div>{pair(back, front, True)}<div class="dont" style="margin-top:6px">Don\'t use</div><div class="cap" style="margin-top:2px">{name}</div></div>' for back, front, name in (
        (BLUE, WATER, "Blue + water: too close, text disappears"), (kit.FUR, kit.MUZZLE, "Fur + muzzle: these belong to the capybara"),
        (BLUE, RED, "Blue + red: vibrates, and red means risk"), (WATER_LIGHT, PAPER, "Water light + white: no contrast"),
        (kit.FUR, BLUE, "Fur as a background: looks like a missing mascot"), ("#FEE75C", PAPER, "Yellow + white: unreadable")))
    book.split("Pairings to avoid", "Usage|pairings to avoid",
               paragraphs("These pairs fail when text or the logo sits on them.",
                          "The tans are a special case: they are the capybara's own colours. Used as a background or for text they look like a piece of the mascot that went missing."),
               f'<div class="grid" style="grid-template-columns:repeat(3,auto);gap:22px 30px;align-items:start">{bad}</div>')
    states = "".join(f'<tr><td><span style="display:inline-block;width:14px;height:14px;border-radius:4px;background:{value};vertical-align:-2px;margin-right:10px"></span>{name}</td>'
                     f'<td class="mono">{value}</td><td>{use}</td></tr>' for name, value, use in (
                         ("Accent", "#1F74C2", "The main button, links, selection"), ("Added", "#4ADE80", "New files"), ("Modified", "#FBBF24", "Changed files; Put aside"),
                         ("Deleted", "#FC8F8F", "Removed files; kept work; Discard"), ("Clash", "#FB923C", "You and someone else changed the same file"),
                         ("Note", "#C084FC", "Notes and mentions"), ("Background", "#23262F", "The window"), ("Text", "#ECEFF8", "Primary text")))
    book.split("Interface colours", "Usage|interface colours",
               paragraphs("Inside the app every colour means one thing, and that meaning must survive in screenshots, the website and the manual.",
                          "When you show the interface, show it as it is: Dark theme, real colours. Do not tint a screenshot to match a campaign.",
                          "Red is reserved for work that could be lost. Never use it for decoration."),
               f'<div style="width:100%"><table><tr><th>Colour</th><th>Value</th><th>Means</th></tr>{states}</table></div>')


def type_section(book):
    """Adds section 04: typography."""
    book.divider("04", "Typography", [("Typefaces", 0), ("Type styles", 1), ("Line heights", 2), ("Text lockups", 3), ("Usage", 4)])
    book.split("Typefaces", "Typefaces",
               paragraphs("<b>Inter</b> is the GitEase typeface, in two weights. It is the font of the app, so the brand and the product read as one.",
                          "<b>JetBrains Mono</b> is for anything typed or copied exactly: ids, file names, error codes.",
                          "Both are free under the SIL Open Font License and ship with the app. Where Inter is missing, fall back to Segoe UI, then the system sans-serif."),
               f'<div class="grid" style="gap:30px;justify-items:start;width:100%"><div><div style="font-size:120px;font-weight:700;letter-spacing:-.04em;line-height:1">Inter Bold</div><div class="cap">Headlines, the wordmark, buttons</div></div>'
               f'<div><div style="font-size:64px;line-height:1">Inter Regular</div><div class="cap">Everything you read for more than a second</div></div>'
               f'<div><div class="mono" style="font-size:40px;line-height:1">JetBrains Mono GE-408</div><div class="cap">Ids, file names, error codes</div></div></div>')
    styles = "".join(f'<tr><td style="font-size:{size}px;font-weight:{weight};line-height:1.05;{extra}">{sample}</td><td class="mono" style="white-space:nowrap">{name}<br>{size} / {line}</td></tr>'
                     for sample, name, size, line, weight, extra in (
                         ("CALMLY SIMPLE", "Display", 64, "0.92", 700, "letter-spacing:-.035em"), ("Nothing is ever lost", "Headline", 40, "1.05", 700, "letter-spacing:-.02em"),
                         ("Go back to any day you like", "Title", 24, "1.2", 700, ""), ("GitEase keeps every version of your work.", "Body", 16, "1.55", 400, ""),
                         ("Saved 3 minutes ago", "Caption", 12, "1.45", 400, "")))
    book.split("Type styles", "Type|styles",
               paragraphs("Five styles cover print and screen. Sizes are for a 1280 px wide layout; scale them together, never one alone.",
                          "<b>Display</b> is the only style set in capitals, and only for a few words."),
               f'<div style="width:100%"><table>{styles}</table></div>')
    book.split("Line heights", "Line|heights",
               paragraphs("Big type sits tight; small type gets room.",
                          "<b>Display</b>: 92% of its size. <b>Headline</b>: 105%. <b>Title</b>: 120%. <b>Body</b>: 155%. <b>Caption</b>: 145%.",
                          "Keep body lines between 45 and 75 characters. Left-aligned, never justified."),
               f'<div class="grid" style="grid-template-columns:1fr 1fr;gap:40px;align-items:start;width:100%"><div><div class="do">Do</div><div class="big" style="font-size:54px;margin-top:10px">Save.<br>Breathe<br>out.</div>'
               f'<p style="font-size:14px;line-height:1.55;margin-top:18px">Every snapshot stays. Go back to any of them, any time, without losing today.</p></div>'
               f'<div><div class="dont">Don\'t</div><div class="big" style="font-size:54px;margin-top:10px;line-height:1.3">Save.<br>Breathe<br>out.</div>'
               f'<p style="font-size:14px;line-height:1.05;margin-top:18px;text-align:justify">Every snapshot stays. Go back to any of them, any time, without losing today.</p></div></div>')
    book.split("Text lockups", "Text|lockups",
               paragraphs("A headline, one supporting line and the logo make a lockup.", "Headline first, in Display. The supporting line in Body, no wider than the headline.",
                          "The logo sits one clear space below, aligned to the left edge of the text."),
               f'<div class="card" style="background:{BLUE};padding:44px;width:520px;color:{PAPER}"><div class="big" style="font-size:66px">Nothing<br>is ever<br>lost.</div>'
               f'<p style="font-size:15px;line-height:1.55;margin:20px 0 34px;max-width:330px">GitEase keeps a copy before anything risky, and offers to bring it back.</p>{book.file("lockup/gitease-lockup-horizontal-on-dark.svg", 190)}</div>')
    rules = "".join(f'<div class="card" style="width:340px"><div class="{kind}">{label}</div><div style="margin-top:12px;{style}">{sample}</div></div>' for kind, label, style, sample in (
        ("do", "Do", "font-size:26px;font-weight:700", "Two weights are enough."), ("dont", "Don't", "font-size:26px;font-style:italic;font-weight:700;text-decoration:underline", "Italics and underlines."),
        ("do", "Do", "font-size:15px;line-height:1.5", "Sentence case for everything except Display."), ("dont", "Don't", "font-size:15px;text-transform:uppercase;letter-spacing:.2em", "Spaced-out capitals for body text."),
        ("do", "Do", "font-size:15px", 'Error codes in mono: <span class="mono">GE-408</span>'), ("dont", "Don't", "font-size:15px;font-family:Georgia,serif", "A second typeface for flavour.")))
    book.split("Usage", "Type|usage",
               paragraphs("Typography in GitEase is quiet on purpose. The capybara brings the personality; the type stays out of the way."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:18px">{rules}</div>')


def in_use_section(book):
    """Adds section 05: the brand in use, and the closing pages."""
    book.divider("05", "Brand<br>in use", [("Brand lines", 0), ("App icon", 1), ("In the app", 2), ("Social", 3), ("Stickers", 4), ("End card", 5), ("Stationery", 6), ("Files", 7)])
    lines = "".join(f'<div class="chip" style="background:{colour};color:{ink};width:340px;height:170px;font-size:{size}px;padding:24px;border-radius:20px">{text}</div>' for text, colour, ink, size in (
        ("Save.<br>Breathe out.", BLUE, PAPER, 34), ("Nothing is<br>ever lost.", "#FEE75C", INK, 34), ("Calmly simple.", "#7FD8A6", INK, 34), ("Version control<br>for the rest of us.", "#F78FB3", PAPER, 28)))
    book.split("Brand lines", "Brand|lines",
               paragraphs("Brand lines are short, calm and literal. They work without a picture.", "Set them in Display on one of the suggested colour pairs. One line per layout.",
                          "These lines are a first draft: keep, change or replace them as the voice settles."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:18px">{lines}</div>')
    icons = "".join(f'<div style="width:40px;height:40px;border-radius:8px;background:#3E4252"></div>' for _ in range(3))
    bar = (f'<div style="width:720px"><div style="background:#14161B;border-radius:14px;padding:12px 18px;display:flex;gap:16px;align-items:center">{icons}'
           f'{book.file("logo/gitease-logo-small.svg", 40)}{icons}</div><div class="cap">Taskbar, 40 px: the small cut</div>'
           f'<div style="display:flex;gap:28px;margin-top:34px;align-items:flex-end">{book.file("logo/gitease-logo.svg", 150)}{book.file("logo/gitease-logo.svg", 96)}{book.file("logo/gitease-logo.svg", 64)}{book.file("logo/gitease-logo-small.svg", 32)}{book.file("logo/gitease-logo-small.svg", 16)}</div>'
           f'<div class="cap">Installer and store listing use the primary logo; shortcuts and tabs use the small cut</div></div>')
    book.split("App icon", "App|icon",
               paragraphs("The app icon is the logo, unchanged. It is never a mascot face and never another colour.",
                          "Windows and Linux get the squircle. macOS, iOS and Android get the square file and mask it themselves.",
                          "The icon set runs from 16 to 1024 px; the two smallest sizes are made from the small cut."), bar)
    def message(look, title, text, button):
        eyes, mouth, item = look
        return (f'<div class="card" style="width:340px;text-align:center;padding:30px 26px">{face(eyes, mouth, item, "Dark", 120, "Standalone").replace("display:block;", "display:block;margin:0 auto;")}'
                f'<div style="font-weight:700;font-size:17px;margin-top:16px">{title}</div><div style="font-size:13px;line-height:1.5;color:#9EA3AE;margin-top:6px">{text}</div>'
                f'<div style="display:inline-block;margin-top:18px;background:{BLUE};color:{PAPER};font-weight:700;font-size:13px;padding:9px 18px;border-radius:8px">{button}</div></div>')
    book.split("In the app", "The mascot|in the app",
               paragraphs("Inside the app the mascot appears without a tile, in moments where the screen would otherwise be empty or tense.",
                          "It appears once per screen, never next to the logo, and never animated in a loop that keeps moving while someone works.",
                          "The words do the explaining. The face only sets the mood."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:20px">{message(("Calm", "Smile", "Halo"), "Everything is saved", "Nothing has changed since your last snapshot.", "Open folder")}'
               f'{message(("Worried", "Wavy", "Sprout"), "You and someone else changed the same file", "Nothing is lost. Choose which one to keep.", "Show me")}</div>')
    avatar = f'<div style="width:200px;height:200px;border-radius:50%;overflow:hidden;background:{BLUE};display:flex;align-items:center;justify-content:center">{book.file("logo/gitease-logo-square.svg", 250)}</div>'
    book.split("Social", "Social|profiles",
               paragraphs("Profile pictures use the square file, so a round crop still shows blue to the edge.", "Keep the capybara's whole face inside the circle.",
                          "Banners use a brand line on blue with the standalone logo at the right."),
               f'<div class="grid" style="gap:30px"><div style="display:flex;gap:30px;align-items:center">{avatar}<div class="cap" style="max-width:200px"><b>Round crop</b>From the square file</div></div>'
               f'<div style="width:680px;height:190px;background:{BLUE};border-radius:16px;display:flex;align-items:center;justify-content:space-between;padding:0 40px;color:{PAPER}">'
               f'<div class="big" style="font-size:46px">Save.<br>Breathe out.</div>{face(width=160, shape="Standalone")}</div></div>')
    stickers = "".join(face(eyes, mouth, item, palette, 118, "Standalone") for _, eyes, mouth, item, palette in kit.EMOTIONS[:12])
    book.split("Stickers", "Stickers &amp;|community",
               paragraphs("Stickers use the standalone mascot, any face, any head item.", "This is where Deadpan, Crying and Angry live.",
                          "People will draw their own capybaras. That is a good sign. Ask only that fan art is not presented as official and never uses the logo tile."),
               f'<div class="grid" style="grid-template-columns:repeat(4,auto);gap:18px 24px">{stickers}</div>', "light")
    book.split("End card", "End|card",
               paragraphs("Videos and presentations end on the standalone logo above the name, centred, on blue.", "Nothing else on the card: no links, no social icons, no line of small print.",
                          "Hold it for at least two seconds."),
               f'<div style="width:680px;height:382px;background:{BLUE};border-radius:16px;display:flex;align-items:center;justify-content:center"><div class="grid" style="gap:14px">{face(width=150, shape="Standalone")}{book.file("wordmark/gitease-wordmark-light.svg", 170)}</div></div>')
    card_front = f'<div style="width:330px;height:190px;background:{BLUE};border-radius:12px;display:flex;align-items:center;justify-content:center">{face(width=120, shape="Standalone")}</div>'
    card_back = (f'<div style="width:330px;height:190px;background:{PAPER};border-radius:12px;padding:24px;color:{INK};display:flex;flex-direction:column;justify-content:space-between">'
                 f'{book.file("lockup/gitease-lockup-horizontal.svg", 130)}<div style="font-size:11.5px;line-height:1.6"><b style="font-size:14px">Your Name</b><br>What you do<br><span class="mono">you@example.com</span></div></div>')
    book.split("Stationery", "Stationery",
               paragraphs("Business cards are blue on the front with the standalone mascot, white on the back with the horizontal lockup.",
                          "Letterheads and invoices carry the horizontal lockup at the top left and nothing else from the brand.",
                          "Print colours are not set yet; see the colour palette page."),
               f'<div class="grid" style="grid-template-columns:auto auto;gap:26px">{card_front}{card_back}</div>')
    tree = ("Logo/\n  GitEase-Brand-Guidelines.pdf   this document\n  BRAND-GUIDELINES.md            the short version\n  gitease-capybara.ai            every part as a layer\n"
            "  gitease-capybara-master.svg    the same layers as SVG\n  emotions/                      16 ready-made faces\n  brand/logo/                    primary, standalone, square, small, black, white\n"
            "  brand/lockup/                  horizontal and stacked, light and dark\n  brand/wordmark/                the name alone\n  brand/png/                     16 to 1024 px, and gitease.ico\n  tools/                         the scripts that make all of it")
    book.split("Files", "Files &amp;|open points",
               paragraphs("Everything in this guide is in the <span class='mono'>Logo</span> folder of the GitEase repository.",
                          "<b>Still open</b>", "No trademark search has been done for the name or the mascot.", "Print colours (CMYK, Pantone) are not defined.",
                          "The mascot has no name.", "Mission, vision and brand lines are a first draft.", "Questions about usage go to the project owner."),
               f'<pre class="mono" style="font-size:12.5px;line-height:1.75;color:{OFF_WHITE}">{tree}</pre>')
    book.add(f'<div class="statement" style="background:{BLUE};flex-direction:column;gap:30px"><div class="grid" style="gap:14px">{face(width=190, shape="Standalone")}{book.file("wordmark/gitease-wordmark-light.svg", 210)}</div></div>')


def index_page(book):
    """Returns the index, built from the recorded section entries."""
    columns = ""
    for number, title, entries, first in book.contents:
        rows = "".join(f"<div><span>{name}</span><span>{first + offset}</span></div>" for name, offset in entries)
        columns += f"<div><h3 class='big'>{number}</h3><h4>{title}</h4>{rows}</div>"
    return f'<div class="big" style="position:absolute;left:56px;top:56px;font-size:72px;color:{BLUE}">Index</div><div class="index">{columns}</div>'


def main(logo_root, out_html):
    """Writes the guidelines HTML; the fonts are read from the repository's resources folder."""
    root = pathlib.Path(logo_root)
    files = {str(path.relative_to(root / "brand")).replace("\\", "/"): path.read_text(encoding="utf-8")
             for path in (root / "brand").rglob("*.svg") if path.name != "brand-sheet.svg"}
    book = Book(files)
    introduction(book)
    logo_section(book)
    colour_section(book)
    type_section(book)
    in_use_section(book)
    book.pages[2] = book.pages[2].replace("INDEX", index_page(book))
    fonts = (root.parent / "resources" / "fonts").as_uri()
    pathlib.Path(out_html).write_text(book.html(fonts), encoding="utf-8")
    print("pages:", len(book.pages))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
