# Vendored SDL3 modules

| Module | Version | Linux source | Windows source |
| --- | --- | --- | --- |
| SDL3 | 3.4.20 | Arch `sdl3` package | Official GitHub `SDL3-devel-3.4.20-{VC,mingw}` |
| SDL3_image | 3.4.8 | Arch `sdl3_image` package | Official GitHub `SDL3_image-devel-3.4.8-{VC,mingw}` |
| SDL3_ttf | 3.2.2 | Built from official source with `SDLTTF_VENDORED=ON` | Official GitHub `SDL3_ttf-devel-3.2.2-{VC,mingw}` |
| SDL3_mixer | 3.2.4 | Arch `sdl3_mixer` package | Official GitHub `SDL3_mixer-devel-3.2.4-{VC,mingw}` |
| SDL3_net | 3.2.0 | Arch `sdl3_net` package | Official GitHub `SDL3_net-devel-3.2.0-{VC,mingw}` |

## Runtime layout

- `lib/linux-x64/lib<module>.so.0` files are the actual shared objects, named
  after their SONAME so the repository does not depend on symlinks.
- `lib/windows-x64/<module>.dll` are the runtime DLLs.
- `lib/windows-x64/<module>.lib` are MSVC import libraries.
- `lib/windows-x64/lib<module>.dll.a` are MinGW import libraries.
- `lib/windows-x64/optional/` contains optional SDL3_image/SDL3_mixer codec
  DLLs.
- `lib/SDL3/include/` contains headers for all modules.
- `lib/SDL3/licenses/` contains the upstream licenses.

## Upstream sources

- https://github.com/libsdl-org/SDL/releases/tag/release-3.4.20
- https://github.com/libsdl-org/SDL_image/releases/tag/release-3.4.8
- https://github.com/libsdl-org/SDL_ttf/releases/tag/release-3.2.2
- https://github.com/libsdl-org/SDL_mixer/releases/tag/release-3.2.4
- https://github.com/libsdl-org/SDL_net/releases/tag/release-3.2.0

The Linux `SDL3_ttf` build uses:

- vendored FreeType
- vendored HarfBuzz
- vendored PlutoSVG/PlutoVG
- `-static-libstdc++ -static-libgcc`

so its only dynamic dependencies are `libSDL3.so.0`, `libm`, and `libc`.

## Integrity

`lib/SDL3/SHA256SUMS` contains checksums for the vendored runtime and import
libraries. Verify them from the repository root with:

```bash
cd lib && sha256sum -c SDL3/SHA256SUMS
```

## Optional Windows codec DLLs

The DLLs in `lib/windows-x64/optional/` are optional format/codec backends
shipped with the official SDL3_image and SDL3_mixer releases. They are
redistributed under their respective upstream licenses (libavif, libgme,
libogg, libopus, libopusfile, libpng, libtiff, libwavpack, libwebp, libxmp).
Remove that folder if you do not need those formats.
