#!/usr/bin/env bash
# Packs a Linux Release build of GitEase as an AppImage with linuxdeploy and its Qt plugin (docs/11).
# Expects the linux-release preset built already, linuxdeploy-x86_64.AppImage and
# linuxdeploy-plugin-qt-x86_64.AppImage on PATH or in ./tools, and qmake for the Qt in use on PATH.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
version="$(sed -nE 's/^[[:space:]]+VERSION[[:space:]]+([0-9.]+).*/\1/p' "$repo/CMakeLists.txt" | head -n1)"
build="$repo/build/linux-release/bin"
appdir="$repo/dist/AppDir"
mkdir -p "$repo/dist"
rm -rf "$appdir"
mkdir -p "$appdir/usr/bin" "$appdir/usr/share/gitease"
cp "$build/GitEase" "$appdir/usr/bin/"
cp -r "$build/resources" "$appdir/usr/bin/resources"
if [ -d "$build/runtime" ]; then cp -r "$build/runtime" "$appdir/usr/bin/runtime"; fi
cp "$repo/LICENSE" "$repo/resources/licenses/LICENSES.md" "$appdir/usr/share/gitease/"

export QML_SOURCES_PATHS="$repo/src/ui/qml"
export VERSION="$version"
linuxdeploy="$(command -v linuxdeploy-x86_64.AppImage || echo "$repo/tools/linuxdeploy-x86_64.AppImage")"
"$linuxdeploy" --appdir "$appdir" \
    --desktop-file "$repo/packaging/linux/gitease.desktop" \
    --icon-file "$repo/packaging/linux/gitease.svg" \
    --plugin qt --output appimage
mv GitEase-*.AppImage "$repo/dist/GitEase-$version-linux-x86_64.AppImage"
echo "APPIMAGE $repo/dist/GitEase-$version-linux-x86_64.AppImage"
