# hackathon2026

Cross-platform C++20/SDL3 project for Windows and Linux. All third-party SDL3
libraries are vendored in `lib/`, installing SDL3 is not needed

## Requirements

### All platforms

- [Visual Studio Code](https://code.visualstudio.com/)
- VS Code extensions: **C/C++** (`ms-vscode.cpptools`) and **CMake Tools**
  (`ms-vscode.cmake-tools`)
- CMake 3.28 or newer
- Ninja

### Linux

```bash
sudo pacman -S --needed base-devel cmake ninja gdb
# Optional: Windows cross-builds and Wine smoke tests
sudo pacman -S --needed mingw-w64-gcc wine
```

### Windows

- Visual Studio 2022 or newer with the **Desktop development with C++**
  workload (MSVC toolchain)
- CMake and Ninja (the versions bundled with Visual Studio are fine)
- CMake Tools loads the MSVC environment automatically. If configuring from a
  terminal instead, use an **x64 Native Tools Command Prompt for VS**.

## Quick start in VS Code

1. Open the repository folder.
2. Press `Ctrl+Shift+P` and run **CMake: Select Configure Preset**.
3. Pick the preset for your machine:
   - Linux: `linux-debug` or `linux-release`
   - Windows: `windows-debug` or `windows-release`
   - Linux, cross-building a Windows binary: `windows-mingw-debug` or
     `windows-mingw-release`
4. Build with `Ctrl+Shift+B` (runs the selected CMake workflow) or
   **CMake: Build**.
5. Press `F5` and choose the matching launch configuration, or run from the
   terminal.

Build outputs:

| Preset | Output |
| --- | --- |
| `linux-debug` | `build/linux-debug/hackathon2026` |
| `linux-release` | `build/linux-release/hackathon2026` |
| `windows-debug` | `build/windows-debug/hackathon2026.exe` |
| `windows-release` | `build/windows-release/hackathon2026.exe` |
| `windows-mingw-debug` | `build/windows-debug/hackathon2026.exe` |
| `windows-mingw-release` | `build/windows-release/hackathon2026.exe` |

SDL runtime libraries are copied next to the executable after every build, so
no `PATH` or `LD_LIBRARY_PATH` changes are required. Runtime assets from
`assets/` are copied next to the executable too, so the game can be launched
from any working directory.

## Game skeleton

The current entry point opens a resizable 1280x720 window, initializes SDL3,
SDL3_ttf, SDL3_mixer, and SDL3_net, loads `assets/textures/placeholder.png`
through `AssetManager`, and renders it centered. Press `Esc` or close the
window to quit.

The reusable pieces are:

- `SdlContext` initializes and shuts down the SDL3 libraries with RAII.
- `Texture` owns an `SDL_Texture` and exposes size and rendering helpers.
- `AssetManager` resolves executable-relative assets and caches textures.
- `Timer` provides stopwatch timing plus frame delta and FPS values.
- `Game` owns the window, renderer, assets, event loop, and update/render hooks.

## Command-line builds

```bash
# Linux
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
./build/linux-debug/hackathon2026

# Windows (run in an x64 Native Tools Command Prompt, or use VS Code)
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
build\windows-debug\hackathon2026.exe

# Cross-compile Windows binaries from Linux
cmake --preset windows-mingw-debug
cmake --build --preset windows-mingw-debug
wine build/windows-debug/hackathon2026.exe
```

On Linux, build all four configurations at once:

```bash
./scripts/build_all.sh
```

You can also use CMake workflows, which configure, build, and test in one step:

```bash
cmake --workflow --preset linux-debug
```

## Repository layout

```
src/                 Project source files
include/             Project headers
assets/              Runtime assets
tests/               Smoke tests
cmake/               CMake helpers and cross toolchain
lib/SDL3/include/    Vendored SDL3 headers
lib/SDL3/licenses/   Vendored library licenses
lib/linux-x64/       Vendored Linux .so files
lib/windows-x64/     Vendored Windows .dll, MSVC .lib, MinGW .dll.a
scripts/             Helper scripts
build/               Generated locally; not committed
```

Source files under `src/` are picked up automatically by CMake, so adding a new
`.cpp` file does not require editing `CMakeLists.txt`.

## Vendored SDL3 versions

| Module | Version |
| --- | --- |
| SDL3 | 3.4.20 |
| SDL3_image | 3.4.8 |
| SDL3_ttf | 3.2.2 |
| SDL3_mixer | 3.2.4 |
| SDL3_net | 3.2.0 |

See `lib/SDL3/VERSIONS.md` for sources and notes.

The Linux `SDL3_ttf` binary is built with vendored FreeType, HarfBuzz, and
PlutoSVG, so it does not require those system packages at runtime. The other
Linux libraries come from Arch packages and only require the system C runtime.

## Refreshing the vendored libraries

- Windows binaries and import libraries:

  ```bash
  ./scripts/vendor_sdl_windows.sh
  ```

- Linux headers and shared libraries:

  ```bash
  ./scripts/vendor_sdl_linux.sh
  ```

Both scripts download from the official SDL GitHub releases and/or copy from
the local Arch installation. Review the diff before committing an upgrade.

## Notes and limitations

- `build/` is generated locally and is intentionally ignored by git. Windows
  machines produce `windows-*` builds; Linux machines can produce all four
  configurations.
- Native Windows builds use MSVC. The MinGW cross presets exist so a Linux
  machine can still produce Windows binaries for quick testing. Prefer MSVC
  when preparing a Windows release.
- The Linux `.so` files are built on Arch Linux and require a compatible glibc.
  If collaborators use much older distributions, build the SDL libraries in a
  matching container.
- Optional SDL3_image and SDL3_mixer codec DLLs are included under
  `lib/windows-x64/optional/` and copied next to the executable.
- Cross-built Windows binaries cannot be debugged directly with the Linux
  launch configuration; run them with Wine or build natively on Windows.
- MinGW cross builds statically link the GCC C++ runtime, so no MinGW runtime
  DLLs need to be shipped. The SDL DLLs are still copied next to the executable.
