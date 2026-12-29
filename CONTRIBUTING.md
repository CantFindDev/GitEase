# Contributing to GitEase

Thank you for helping. You don't have to write C++ to be useful here.

## Without writing code

- **Found a bug?** Open an issue with what you did, what you expected and what happened. Messages carry a code
  (`GE-408`): include it. **Help → Show the log** has the details; read them before you paste, they name your files.
- **Wording:** every sentence is in [`resources/i18n/en.json`](resources/i18n/en.json).
- **Translations:** copy the keys you translate into `resources/i18n/<language>.json`; missing ones fall back to English.
  Check with `python tools/check-translations.py`.
- **Themes and icons:** [`resources/themes/`](resources/themes) and [`resources/icons/`](resources/icons).
- **The manual:** Markdown pages in [`resources/manual/en/`](resources/manual/en).

A Debug build reads these straight from the source folder, so you see a change without rebuilding.

## Code

1. Build it and run the tests: [BUILDING.md](BUILDING.md).
2. For anything bigger than a small fix, open an issue first. Code comments that point to `docs/...`
   mean the maintainer's own design notes, which are not published.
3. Make a branch, keep one topic per pull request, and add a test for new logic.
4. Before you open it:

   ```sh
   python tools/check-wording.py
   python tools/check-icons.py
   python tools/check-translations.py
   python tools/check-secrets.py
   ```

   Then build with warnings as errors and run all tests (`tools\build-windows.ps1 -Test` does both on Windows). For a
   change to the interface, add a before and after picture.

Commit messages follow [Conventional Commits](https://www.conventionalcommits.org): `fix: keep the title while a save
fails`.

## The rules that matter

- **Nothing is ever lost.** Anything that could lose work keeps a copy first and offers a way back.
- **No Git jargon** where a non-programmer sees it. Use the words `resources/i18n/en.json` already uses.
- **No text, colour, size or icon path in C++.** Use `L("key")`, `themeColor("…")`, `themeSpace("…")`, `themeIcon("…")`.
- **Layers point one way:** `platform ← core ← ui ← app`. `core` never includes a widget header, and the interface never
  runs Git itself.
- **A short comment above every function** saying what it is for, and almost none inside.
- **Only add what may be published here:** your own work, or files whose licence allows it, listed in
  [LICENSES.md](resources/licenses/LICENSES.md).

By contributing you agree that your work is published under the project's licence, [GPL-3.0-or-later](LICENSE).
