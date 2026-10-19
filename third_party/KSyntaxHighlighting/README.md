# KSyntaxHighlighting

KDE Frameworks **syntax-highlighting 6.24.0** (the last release that builds with Qt 6.8; 6.25 needs 6.9),
from <https://download.kde.org/stable/frameworks/6.24/syntax-highlighting-6.24.0.tar.xz>,
SHA-256 `061c5946dc6170ecfa91b9c7d4faa5ec81eb53bb5f86eda861c2ce748a65486d`. The library is MIT; the
language definitions each carry their own licence (`license=` in each file; most MIT or LGPL, about 40 GPL),
see `LICENSES/` and `resources/licenses/LICENSES.md`. Built by `cmake/KSyntaxHighlighting.cmake` without
extra-cmake-modules; GitEase colours from its own `color.syntax.*` tokens (`src/ui/widgets/SyntaxColours`).

What is kept: `src/lib` (without `definitiondownloader`, `htmlhighlighter`, `ansihighlighter`),
`src/indexer/katehighlightingindexer.cpp`, `data/syntax`, `data/schema/language.xsd`, `data/themes`
(Repository loads them; GitEase does not use their colours), `LICENSES`, upstream's README as
`UPSTREAM-README.md`.

Added for GitEase:

- `gitease/`: the headers ECM would generate (`ksyntaxhighlighting_export.h`, `_version.h`, `_logging.h/.cpp`).
- `include/KSyntaxHighlighting/`: forwarding headers, so code includes `<KSyntaxHighlighting/Repository>`.
- `data/generated/`: the definitions upstream generates at build time, made once so the build needs no Perl
  or Python: `generate-html.pl` (PHP and Twig variants of html, css, javascript, javascript-react,
  typescript and mustache), `generate-doxygenlua.pl`, `generate-xslt.pl` (run by its full path),
  `generate-jsonc.pl`. The Jinja variants are left out.

Changed for Qt 6.8 (three `QStringView + QString` sums and one `QChar + QChar` that only Qt 6.9 accepts):

- `src/indexer/katehighlightingindexer.cpp` lines 1623, 1632, 3501: `u"…"_sv +` → `QStringLiteral("…") +`.
- `src/lib/highlightingdata.cpp` line 144: `c.toLower() + c.toUpper()` → `QString(c.toLower()) + c.toUpper()`.

To leave a definition out (e.g. for its licence), add its file name to the CMake cache list
`GITEASE_SYNTAX_LEFT_OUT`.
