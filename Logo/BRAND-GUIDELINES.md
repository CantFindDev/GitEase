# GitEase brand guidelines

This is the short version. The full guide is `GitEase-Brand-Guidelines.pdf` in this folder.

![Every logo version and the colours](brand/brand-sheet.png)

## 1. The idea

GitEase is a Git client for people who are not programmers. The logo is a capybara floating in calm water with a
sprout on its head: the calmest animal there is, at ease, with something small growing. It says "easy" before it
says "Git".

The capybara is the logo and the mascot at once. The calm face in the blue tile is the logo. Every other face is
the mascot reacting to something.

## 2. The name

- Written **GitEase**: one word, capital G, capital E.
- Never "Git Ease", "Gitease", "GITEASE" or "gitEase". In a URL or a file name, `gitease`.
- The capybara has no name yet. Until it has one, call it "the GitEase capybara".

## 3. Logo versions

| Version | File | Use it for |
|---|---|---|
| Primary | `brand/logo/gitease-logo.svg` | Everywhere, at 48 px and larger |
| Standalone | `brand/logo/gitease-logo-standalone.svg` | No tile, the water is its own pool: stickers, splash screen, coloured cards. Never as an app icon |
| Small cut | `brand/logo/gitease-logo-small.svg` | Under 48 px: taskbar, favicon, window title |
| Square | `brand/logo/gitease-logo-square.svg` | Stores and systems that cut the corners themselves (iOS, macOS, Android) |
| Black | `brand/logo/gitease-logo-black.svg` | One-colour print, stamps, engraving, on light backgrounds |
| White | `brand/logo/gitease-logo-white.svg` | One-colour use on dark or coloured backgrounds |
| Horizontal lockup | `brand/lockup/gitease-lockup-horizontal.svg` | Headers, the website, documents |
| Stacked lockup | `brand/lockup/gitease-lockup-stacked.svg` | Splash screen, square spaces, posters |
| Wordmark | `brand/wordmark/gitease-wordmark-dark.svg` | Only where the logo is already visible nearby |

Lockups and the wordmark have an `-on-dark` / `-light` twin with the name in off-white for dark backgrounds.

Ready-made bitmaps are in `brand/png/` (16 to 1024 px) with `gitease.ico` for Windows. The 16 and 32 px files
are made from the small cut, the rest from the primary logo.

## 4. The tile shape

- The tile is a **squircle**: a superellipse with exponent 5, the continuous corner Apple uses. It is never a
  rectangle with plain rounded corners.
- Where a platform masks icons itself, hand it the **square** version and let the platform cut the corners.
  Do not hand it the squircle: it would be cut twice.
- Without a tile, only the standalone version is used: its water is drawn as a pool of its own.

## 5. Clear space and size

- **Clear space:** keep a margin of one quarter of the tile's width free on every side of the logo or lockup.
  Nothing else enters it: no text, no edge, no other logo.
- **Minimum sizes:**

| Version | Screen | Print |
|---|---|---|
| Primary logo | 48 px | 12 mm |
| Small cut | 16 px | 5 mm |
| Horizontal lockup | 120 px wide | 30 mm wide |
| Stacked lockup | 96 px wide | 24 mm wide |

- Below 48 px always switch to the small cut. It has a bigger face, no blush and one wave, so it stays readable.

## 6. Colour

| Name | HEX | RGB | Where |
|---|---|---|---|
| Tile blue | `#1F74C2` | 31, 116, 194 | The tile. Also the app's accent colour |
| Water | `#5AAEF5` | 90, 174, 245 | Upper wave |
| Water light | `#8CC8FA` | 140, 200, 250 | Lower wave |
| Fur | `#D9A066` | 217, 160, 102 | Head and ears |
| Muzzle | `#EDC597` | 237, 197, 151 | The light patch around the nose |
| Ear | `#B97C45` | 185, 124, 69 | Inside of the ears |
| Ink | `#4A2E1F` | 74, 46, 31 | Eyes, nose, mouth |
| Blush | `#F4978E` | 244, 151, 142 | Cheeks |
| Leaf | `#3DBB62` | 61, 187, 98 | Stem and back leaf |
| Leaf light | `#6EE08A` | 110, 224, 138 | Front leaf |
| Wordmark | `#1B1D24` | 27, 29, 36 | The name on light backgrounds |
| Wordmark light | `#ECEFF8` | 236, 239, 248 | The name on dark backgrounds |

CMYK and Pantone values are not defined yet. Before the first print job, have the printer proof these colours
and add the agreed values here.

**Backgrounds that work:** white, off-white, the app's dark `#23262F`, and black. On a photo or a busy
background, use the black or white version on a calm area.

**Backgrounds to avoid:** blues close to the tile (the tile disappears) and tans close to the fur.

### Other tile colours

The Illustrator file carries seven more colour sets: Blurple, Dark, Navy, Pink, Mint, Sky and Red. They are for
the mascot (stickers, seasonal art, in-app moods), **not** for the logo. The logo is always blue.

Always switch the tile and the water to the same colour set.

## 7. Type

- **Wordmark and headlines:** Inter Bold. The wordmark in the lockup files is outlined, so it needs no font.
- **Body text:** Inter Regular. **Code and ids:** JetBrains Mono.
- **Fallback where Inter is missing:** Segoe UI, then the system sans-serif.
- Both families are under the SIL Open Font License and ship with the app in `resources/fonts/`.
- Never rebuild the wordmark by typing "GitEase" in another font. Use the file.
- The wordmark is set with the font's default spacing and no kerning adjustments. Do not track it tighter or wider.

## 8. The mascot

The capybara can show a feeling. The parts live in `gitease-capybara.ai` and `gitease-capybara-master.svg`;
sixteen ready-made faces are in `emotions/`.

| Face | Use it when |
|---|---|
| Calm | The logo. Also: nothing to do, everything saved |
| Happy, Joy, Party | Something worked: saved, synced, first project |
| Wink, Sparkle, Love | Tips, welcome screens, thank-you notes |
| Surprised | Something unexpected but harmless |
| Worried, Suspicious | A warning the person should read before going on |
| Sad | Something could not be done, and nothing was lost |
| Dizzy | A clash that needs a decision |
| Asleep | Waiting, offline, paused |
| Deadpan | Jokes and stickers only |
| Crying, Angry | Stickers and community art only |

Rules for the mascot:

- **Never use Crying or Angry inside the app.** GitEase promises that nothing is ever lost; a crying mascot
  says the opposite. Errors use Worried or Sad.
- One thing on its head at a time. The sprout belongs to the logo; the other items are for the mascot.
- The fur, muzzle, ink and blush colours never change. Only the tile, the water and the head item do.
- The light muzzle patch always stays. Without it the face stops reading as this capybara.
- The line under the nose always reaches the mouth.
- It always sits in water. Do not draw the rest of its body, give it arms, or stand it on land.
- The faces are drawn from the parts in the master file. Do not redraw them by hand or have them generated.

## 9. Don'ts

- Don't stretch, squash, tilt or rotate the logo.
- Don't recolour the logo or put the calm face on a tile that is not blue.
- Don't add a shadow, outline, glow, gradient or texture.
- Don't swap the squircle for a circle, a plain rounded square or no tile at all.
- Don't move, resize or re-space the tile and the name inside a lockup.
- Don't use the primary logo under 48 px or the small cut above 64 px.
- Don't put the logo on a background it sinks into.
- Don't crop the tile or let anything overlap it.
- Don't use a mascot face where the logo belongs (app icon, installer, store listing, letterhead).

## 10. Files and how they are made

```
Logo/
  GitEase-Brand-Guidelines.pdf the full guide, 50 pages
  BRAND-GUIDELINES.md          this file
  gitease-capybara.ai          every part as a layer: toggle eyes, mouth, head item, colour, shape
  gitease-capybara-master.svg  the same layers as SVG
  emotions/                    16 ready-made faces
  brand/                       logo versions, lockups, wordmark, PNGs, .ico, overview sheet
  tools/                       the scripts that generate all of the above
```

In the Illustrator file, `Background` and `Water` each hold a `Squircle`, a `Square` and a `Standalone` folder. For the
standalone logo, hide both `Squircle` folders and show `Water Standalone`. To get the square
version, hide both `Squircle` folders and show both `Square` folders.

Nothing in `emotions/` or `brand/` is edited by hand. Change the drawing in `tools/make_capybara_kit.py` or
`tools/make_brand_kit.py`, then run:

```powershell
python Logo\tools\make_capybara_kit.py Logo
python Logo\tools\make_brand_kit.py svg Logo
```

The faces the app itself shows live in `resources/mascot/` (no tile, the water as a pool, the `Dark` colour
set). They come from the `APP_FACES` table of the same script:

```powershell
python Logo\tools\make_capybara_kit.py Logo resources\mascot
```

`tools/build_ai.jsx` rebuilds the `.ai` from the master SVG in Illustrator; the folder path at its top is
per-machine. The PNG set and the `.ico` come from `make_brand_kit.py icons` and two 1024 px renders of the
primary logo and the small cut. The PDF is `tools/make_brand_pdf.py` printed to PDF from Chrome at 1280 x 720 px pages.

## 11. Open points

- No trademark search has been done for the name or the mascot. Do one before public launch.
- Print colours (CMYK, Pantone) are not defined.
- The app itself still uses its old icon; `packaging/` and the window icon have not been switched to this logo.
- The mascot has no name.

Questions about usage go to the project owner.
