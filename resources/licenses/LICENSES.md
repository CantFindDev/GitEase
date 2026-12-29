# Open source in GitEase

GitEase itself is free software under the GNU General Public License, version 3 or later: the full text is the
`LICENSE` file shipped with it, its source is at <https://github.com/CantFindDev/GitEase>.

GitEase is built on the work of these projects. Each keeps its own licence; the full texts are linked
or shipped beside GitEase as noted.

## Programs shipped with GitEase

| Component | Version | Licence | Full text |
|---|---|---|---|
| Git (MinGit, Git for Windows) | 2.55.0 | GNU GPL v2 | `LICENSE.txt` in the bundled `git` folder; <https://github.com/git-for-windows/git/blob/main/COPYING> |
| Git LFS | 3.8.0 | MIT | <https://github.com/git-lfs/git-lfs/blob/main/LICENSE.md> |

Git and Git LFS run as separate programs; GitEase starts them and reads their output. Their source is
available at the links above.

## Libraries

| Component | Licence | Full text |
|---|---|---|
| Qt 6.8.3 (Core, Gui, Widgets, Concurrent, Network, Svg, Multimedia, Qml, Quick, QuickWidgets) | GNU LGPL v3 | <https://www.gnu.org/licenses/lgpl-3.0.html>; Qt's source: <https://download.qt.io/archive/qt/6.8/6.8.3/> |
| Qt Quick 3D, Qt Quick Timeline, Qt Shader Tools | GNU GPL v3 (this is why GitEase is under the GPL too) | <https://www.gnu.org/licenses/gpl-3.0.html>; Qt's source: as above |
| FFmpeg (through Qt Multimedia) | GNU LGPL v2.1 or later | <https://ffmpeg.org/legal.html> |
| assimp (Qt Quick 3D's model importer, `assetimporters/assimp.dll`) | BSD 3-Clause | <https://github.com/assimp/assimp/blob/master/LICENSE> |
| TinySoundFont | MIT | below |
| KSyntaxHighlighting 6.24 (KDE Frameworks; colours code) | MIT; its language definitions each under their own licence (mostly MIT or LGPL; about 40, among them Go and JSON, GPL, all shipped: the owner, 2026-10-19) | <https://invent.kde.org/frameworks/syntax-highlighting>; texts in `third_party/KSyntaxHighlighting/LICENSES` |
| gif-h (writes animated GIF profile pictures) | Public domain | <https://github.com/charlietangora/gif-h> |

## Fonts and sounds

| Component | Licence | Full text |
|---|---|---|
| Inter | SIL Open Font License 1.1 | `fonts/Inter-OFL.txt` |
| JetBrains Mono | SIL Open Font License 1.1 | `fonts/JetBrainsMono-OFL.txt` |
| Upright Piano KW (the MIDI piano) | CC0 1.0 (public domain) | `sounds/piano-LICENSE.txt` |

## TinySoundFont licence

Copyright (C) 2017-2023 Bernhard Schelling (Based on SFZero, Copyright (C) 2012 Steve Folta,
https://github.com/stevefolta/SFZero)

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
