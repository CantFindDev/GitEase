#!/usr/bin/env bash
# macOS/Linux twin of fetch-runtime.ps1: downloads the Git LFS that GitEase ships with, pinned and
# checksummed in tools/runtime.json, into third_party/runtime/<platform>/.
# Git itself is not bundled here: macOS and Linux always have one (Command Line Tools, the distro's
# package), and GitEase prefers the installed one anyway.
#
#   tools/fetch-runtime.sh                 # guesses the platform
#   tools/fetch-runtime.sh linux-x64
#   tools/fetch-runtime.sh macos-universal # both chips in one, for the release app
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(dirname "$here")"
manifest="$here/runtime.json"

platform="${1:-}"
if [ -z "$platform" ]; then
    case "$(uname -s)-$(uname -m)" in
        Darwin-arm64)  platform="macos-arm64" ;;
        Darwin-x86_64) platform="macos-x64" ;;
        Linux-x86_64)  platform="linux-x64" ;;
        *) echo "Unknown platform $(uname -s)-$(uname -m); pass one of: macos-arm64 macos-x64 macos-universal linux-x64" >&2; exit 1 ;;
    esac
fi

# The universal app (docs/11) gets one Git LFS for both chips, made from the two pinned downloads.
if [ "$platform" = "macos-universal" ]; then
    "$0" macos-arm64
    "$0" macos-x64
    target="$root/third_party/runtime/macos-universal"
    rm -rf "$target"; mkdir -p "$target/git-lfs"
    lipo -create "$root/third_party/runtime/macos-arm64/git-lfs/git-lfs" "$root/third_party/runtime/macos-x64/git-lfs/git-lfs" \
        -output "$target/git-lfs/git-lfs"
    chmod +x "$target/git-lfs/git-lfs"
    cp "$root/third_party/runtime/macos-arm64/git-lfs/.version" "$target/git-lfs/.version"
    lipo -info "$target/git-lfs/git-lfs"
    echo
    echo "Ready: $target"
    exit 0
fi

target="$root/third_party/runtime/$platform"
cache="$root/third_party/downloads"
mkdir -p "$target" "$cache"

read_field() { # <part> <field>
    python3 -c "import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]][sys.argv[3]][sys.argv[4]])" \
        "$manifest" "$platform" "$1" "$2"
}

parts="$(python3 -c "import json,sys; print(' '.join(json.load(open(sys.argv[1]))[sys.argv[2]].keys()))" "$manifest" "$platform")"

for part in $parts; do
    version="$(read_field "$part" version)"
    url="$(read_field "$part" url)"
    want="$(read_field "$part" sha256)"
    kind="$(read_field "$part" archive)"
    into="$target/$(read_field "$part" into)"

    if [ -f "$into/.version" ] && [ "$(cat "$into/.version")" = "$version" ]; then
        echo "$part $version is already in place."
        continue
    fi

    file="$cache/$(basename "$url")"
    [ -f "$file" ] || { echo "Downloading $part $version ..."; curl -fLo "$file" "$url"; }

    if command -v sha256sum >/dev/null; then got="$(sha256sum "$file" | cut -d' ' -f1)"
    else got="$(shasum -a 256 "$file" | cut -d' ' -f1)"; fi
    if [ "$got" != "$want" ]; then
        rm -f "$file"
        echo "$part does not match the checksum in runtime.json (got $got). The download was removed." >&2
        exit 1
    fi

    rm -rf "$into"; mkdir -p "$into"
    case "$kind" in
        zip)    unzip -q "$file" -d "$into" ;;
        tar.gz) tar -xzf "$file" -C "$into" ;;
        *) echo "unknown archive kind '$kind'" >&2; exit 1 ;;
    esac
    # The archives keep everything in one folder; lift the executable to the top.
    found="$(find "$into" -name 'git-lfs' -type f -print -quit || true)"
    if [ -n "$found" ] && [ "$found" != "$into/git-lfs" ]; then
        mv "$found" "$into/git-lfs"
        chmod +x "$into/git-lfs"
    fi
    echo "$version" > "$into/.version"
    echo "$part $version -> $into"
done

echo
echo "Ready: $target"
