#!/usr/bin/env bash
# Packs a macOS Release build of GitEase as a .dmg with macdeployqt and hdiutil (docs/11). Unsigned:
# signing and notarization go between macdeployqt and hdiutil later. One universal app for every Mac
# (Apple Silicon and Intel; the owner, 2026-10-06): the macos-release preset builds both, and this checks it.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
version="$(sed -nE 's/^[[:space:]]+VERSION[[:space:]]+([0-9.]+).*/\1/p' "$repo/CMakeLists.txt" | head -n1)"
app="$repo/build/macos-release/bin/GitEase.app"
program="$app/Contents/MacOS/GitEase"
# Refuse a build that would not start on one of the two kinds of Mac.
for want in arm64 x86_64; do
    if ! lipo -archs "$program" | tr ' ' '\n' | grep -qx "$want"; then
        echo "GitEase.app is not universal (has: $(lipo -archs "$program")). Build with the macos-release preset." >&2
        exit 1
    fi
done
arch="universal"
# macdeployqt comes from PATH (CI) or, when it is not there, from the Qt this build was made with.
deploy="$(command -v macdeployqt || true)"
if [ -z "$deploy" ]; then
    qt="$(sed -nE 's|^Qt6_DIR:[A-Z]+=(.*)/lib/cmake/Qt6$|\1|p' "$repo/build/macos-release/CMakeCache.txt" 2>/dev/null | head -n1)"
    deploy="$qt/bin/macdeployqt"
fi
if [ ! -x "$deploy" ]; then
    echo "macdeployqt not found. Put Qt's bin folder on PATH (for example ~/Qt/6.8.3/macos/bin)." >&2
    exit 1
fi
stage="$repo/dist/macos"
rm -rf "$stage"
mkdir -p "$stage"
cp -R "$app" "$stage/"
# The build copies resources/ into the app only when the program is linked again, and never removes a
# file: a change to resources alone, or a removed file, would otherwise ship stale. Copy them fresh.
rm -rf "$stage/GitEase.app/Contents/Resources/resources"
cp -R "$repo/resources" "$stage/GitEase.app/Contents/Resources/resources"
cp "$repo/LICENSE" "$repo/resources/licenses/LICENSES.md" "$stage/GitEase.app/Contents/Resources/"
"$deploy" "$stage/GitEase.app" -qmldir="$repo/src/ui/qml" -always-overwrite 2> >(grep -v 'no file at .*\(libpq\|libmimerapi\|libiodbc\)' >&2)
# GitEase uses no database: Qt's database plugins (and the libraries they look for) stay out.
rm -rf "$stage/GitEase.app/Contents/PlugIns/sqldrivers"
# macdeployqt leaves out Qt Quick 3D's model importer, which opens every FBX, OBJ and glTF: without
# it each model says it can't be opened. Its frameworks are already in the bundle; it only needs to find them.
qtplugins="$(dirname "$(dirname "$deploy")")/plugins"
mkdir -p "$stage/GitEase.app/Contents/PlugIns/assetimporters"
cp "$qtplugins/assetimporters/libassimp.dylib" "$stage/GitEase.app/Contents/PlugIns/assetimporters/"
install_name_tool -add_rpath @loader_path/../../Frameworks \
    "$stage/GitEase.app/Contents/PlugIns/assetimporters/libassimp.dylib" 2>/dev/null || true
# macdeployqt changed the programs inside: sign the whole app again, with the same certificate as the
# builds when this Mac has one ("GitEase Developer", docs/11), else ad hoc so it still starts.
identity="${GITEASE_SIGN_IDENTITY:-}"
if [ -z "$identity" ] && security find-identity -p codesigning 2>/dev/null | grep -q '"GitEase Developer"'; then
    identity="GitEase Developer"
fi
codesign --force --deep --timestamp=none --sign "${identity:--}" "$stage/GitEase.app"
codesign --verify --deep --strict "$stage/GitEase.app"
# Every program in the bundle must run on both chips, the bundled Git LFS included.
while IFS= read -r -d '' binary; do
    if file "$binary" | grep -q "Mach-O" && ! lipo -archs "$binary" 2>/dev/null | grep -q "arm64.*x86_64\|x86_64.*arm64"; then
        echo "Not universal: $binary ($(lipo -archs "$binary" 2>/dev/null))" >&2
        exit 1
    fi
done < <(find "$stage/GitEase.app/Contents" -type f \( -perm -u+x -o -name '*.dylib' \) -print0)
ln -s /Applications "$stage/Applications"
dmg="$repo/dist/GitEase-$version-macos-$arch.dmg"
rm -f "$dmg"
hdiutil create -volname "GitEase $version" -srcfolder "$stage" -ov -format UDZO "$dmg" 2> >(grep -v 'is deprecated' >&2)
echo "DMG $dmg"
