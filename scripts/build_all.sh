#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

if ! command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1; then
    echo "error: x86_64-w64-mingw32-g++ not found; install mingw-w64 first" >&2
    exit 1
fi

for preset in linux-debug linux-release windows-mingw-debug windows-mingw-release; do
    echo "=== ${preset} ==="
    cmake --preset "$preset"
    cmake --build --preset "$preset"
done

echo
echo "Artifacts:"
echo "  build/linux-debug/hackathon2026"
echo "  build/linux-release/hackathon2026"
echo "  build/windows-debug/hackathon2026.exe"
echo "  build/windows-release/hackathon2026.exe"
