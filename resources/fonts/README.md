# The fonts GitEase ships with

`ThemeController::installFonts` registers every `.ttf` and `.otf` in this folder at startup, and the
theme files name them first in `type.family` / `type.mono` (see `docs/09`). A build without this
folder still runs: the platform's own UI font is next in the list.

| Font | Version | Weights here | Licence | Source |
|---|---|---|---|---|
| Inter | 4.1 | Regular, Bold | SIL Open Font License 1.1 (`Inter-OFL.txt`) | https://github.com/rsms/inter/releases/tag/v4.1 |
| JetBrains Mono | 2.304 | Regular, Bold | SIL Open Font License 1.1 (`JetBrainsMono-OFL.txt`) | https://github.com/JetBrains/JetBrainsMono/releases/tag/v2.304 |

Only Regular and Bold are here, because nothing asks for a weight in between yet. When a weight
token arrives, add Inter Medium and SemiBold from the same release — the `extras/ttf` folder inside
the zip — and nothing else changes.

The OFL requires the licence to travel with the font, which is why each `*-OFL.txt` sits beside it
and both fonts belong in `LICENSES.md` when packaging lands (`docs/11`).
