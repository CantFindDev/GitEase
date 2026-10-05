#!/usr/bin/env bash
# Packs a macOS Release build of GitEase as a .dmg with macdeployqt and hdiutil (docs/11). Unsigned:
# signing and notarization go between macdeployqt and hdiutil later. One build per architecture until the
# owner chooses a universal binary.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
version="$(sed -nE 's/^[[:space:]]+VERSION[[:space:]]+([0-9.]+).*/\1/p' "$repo/CMakeLists.txt" | head -n1)"
arch="$(uname -m)"
app="$repo/build/macos-release/bin/GitEase.app"
stage="$repo/dist/macos"
rm -rf "$stage"
mkdir -p "$stage"
cp -R "$app" "$stage/"
cp "$repo/resources/licenses/LICENSES.md" "$stage/GitEase.app/Contents/Resources/"
macdeployqt "$stage/GitEase.app" -qmldir="$repo/src/ui/qml" -always-overwrite
ln -s /Applications "$stage/Applications"
dmg="$repo/dist/GitEase-$version-macos-$arch.dmg"
rm -f "$dmg"
hdiutil create -volname "GitEase $version" -srcfolder "$stage" -ov -format UDZO "$dmg"
echo "DMG $dmg"
