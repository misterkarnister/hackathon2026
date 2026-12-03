#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/lib/linux-x64"
INCLUDE="$ROOT/lib/SDL3/include"
LICENSES="$ROOT/lib/SDL3/licenses"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$DEST" "$INCLUDE" "$LICENSES"

for pkg in sdl3 sdl3_image sdl3_ttf sdl3_net; do
    if ! pacman -Q "$pkg" >/dev/null 2>&1; then
        echo "error: ${pkg} is not installed" >&2
        echo "       install it with: sudo pacman -S ${pkg}" >&2
        exit 1
    fi
done

copy_lib() {
    local module="$1"
    local source
    source="$(readlink -f "/usr/lib/lib${module}.so.0")"
    cp "$source" "$DEST/lib${module}.so.0"
}

copy_lib SDL3
copy_lib SDL3_image
copy_lib SDL3_net

if pacman -Q sdl3_mixer >/dev/null 2>&1; then
    cp "$(readlink -f /usr/lib/libSDL3_mixer.so.0)" "$DEST/libSDL3_mixer.so.0"
    cp -a /usr/include/SDL3_mixer "$INCLUDE/"
    cp /usr/share/licenses/sdl3_mixer/LICENSE "$LICENSES/LICENSE-SDL3_mixer.txt" 2>/dev/null || true
else
    echo "sdl3_mixer is not installed; fetching the Arch package..."
    curl -fL --retry 3 -o "$TMP/sdl3_mixer.pkg.tar.zst" \
        https://archlinux.org/packages/extra/x86_64/sdl3_mixer/download/
    mkdir -p "$TMP/mixer"
    tar --zstd -xf "$TMP/sdl3_mixer.pkg.tar.zst" -C "$TMP/mixer"
    cp "$TMP/mixer/usr/lib/libSDL3_mixer.so.0.2.4" "$DEST/libSDL3_mixer.so.0"
    cp -a "$TMP/mixer/usr/include/SDL3_mixer" "$INCLUDE/"
    cp "$TMP/mixer/usr/share/licenses/SDL3_mixer/LICENSE.txt" \
        "$LICENSES/LICENSE-SDL3_mixer.txt" 2>/dev/null || true
fi

for entry in "sdl3:SDL3" "sdl3_image:SDL3_image" "sdl3_ttf:SDL3_ttf" "sdl3_net:SDL3_net"; do
    pkg="${entry%%:*}"
    header="${entry##*:}"
    cp -a "/usr/include/${header}" "$INCLUDE/" 2>/dev/null || true
    cp "/usr/share/licenses/${pkg}/LICENSE" "$LICENSES/LICENSE-${header}.txt" 2>/dev/null || true
done

# SDL3_ttf's distro build links against HarfBuzz/FreeType/GLib. Build a
# self-contained copy with SDLTTF_VENDORED=ON so only SDL3/libc are required.
echo "Building self-contained SDL3_ttf..."
curl -fL --retry 3 -o "$TMP/SDL3_ttf.tar.gz" \
    https://github.com/libsdl-org/SDL_ttf/releases/download/release-3.2.2/SDL3_ttf-3.2.2.tar.gz
mkdir -p "$TMP/SDL3_ttf"
tar -xzf "$TMP/SDL3_ttf.tar.gz" -C "$TMP/SDL3_ttf" --strip-components=1
(cd "$TMP/SDL3_ttf" && sh external/download.sh)
cmake -S "$TMP/SDL3_ttf" -B "$TMP/SDL3_ttf-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_SHARED_LIBS=ON \
    -DSDLTTF_VENDORED=ON \
    -DSDLTTF_SAMPLES=OFF \
    -DSDLTTF_INSTALL=OFF \
    -DCMAKE_SHARED_LINKER_FLAGS="-static-libstdc++ -static-libgcc"
cmake --build "$TMP/SDL3_ttf-build" --parallel
cp "$TMP/SDL3_ttf-build/libSDL3_ttf.so.0.2.2" "$DEST/libSDL3_ttf.so.0"

echo "Vendored Linux SDL3 modules into $DEST"
