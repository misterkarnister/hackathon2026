#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/lib/windows-x64"
INCLUDE="$ROOT/lib/SDL3/include"
LICENSES="$ROOT/lib/SDL3/licenses"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$DEST/optional" "$INCLUDE" "$LICENSES"

# module repo version asset-prefix
MODULES=(
    "SDL3 SDL 3.4.20 SDL3-devel"
    "SDL3_image SDL_image 3.4.8 SDL3_image-devel"
    "SDL3_ttf SDL_ttf 3.2.2 SDL3_ttf-devel"
    "SDL3_mixer SDL_mixer 3.2.4 SDL3_mixer-devel"
    "SDL3_net SDL_net 3.2.0 SDL3_net-devel"
)

for entry in "${MODULES[@]}"; do
    read -r module repo version asset <<<"$entry"
    base="https://github.com/libsdl-org/${repo}/releases/download/release-${version}/${asset}-${version}"

    echo "Downloading ${module} ${version}..."
    curl -fL --retry 3 -o "$TMP/${module}-vc.zip" "${base}-VC.zip"
    curl -fL --retry 3 -o "$TMP/${module}-mingw.zip" "${base}-mingw.zip"

    mkdir -p "$TMP/${module}-vc" "$TMP/${module}-mingw"
    unzip -q "$TMP/${module}-vc.zip" -d "$TMP/${module}-vc"
    unzip -q "$TMP/${module}-mingw.zip" -d "$TMP/${module}-mingw"

    vc_root="$(find "$TMP/${module}-vc" -mindepth 1 -maxdepth 1 -type d | head -n1)"
    mingw_root="$(find "$TMP/${module}-mingw" -mindepth 1 -maxdepth 1 -type d | head -n1)"

    cp "$vc_root/lib/x64/${module}.dll" "$DEST/"
    cp "$vc_root/lib/x64/${module}.lib" "$DEST/"
    cp "$mingw_root/x86_64-w64-mingw32/lib/lib${module}.dll.a" "$DEST/"

    if [ -d "$vc_root/lib/x64/optional" ]; then
        cp "$vc_root/lib/x64/optional/"*.dll "$DEST/optional/"
    fi
    if [ -d "$vc_root/include" ]; then
        cp -a "$vc_root/include/." "$INCLUDE/"
    fi
    if [ -f "$vc_root/LICENSE.txt" ]; then
        cp "$vc_root/LICENSE.txt" "$LICENSES/LICENSE-${module}.txt"
    fi
done

echo "Vendored Windows SDL3 modules into $DEST"
