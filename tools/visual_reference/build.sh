#!/bin/sh
# Build local helpers for CrossOver visual-reference validation.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/visual-ref/tools"
mkdir -p "$OUT"
clang -O2 -framework CoreGraphics -framework ImageIO -framework CoreFoundation \
    "$ROOT/tools/visual_reference/capture_window.c" -o "$OUT/capture_window"
clang++ -std=c++17 -O2 -w -I"$ROOT/engine/third_party" \
    "$ROOT/tools/visual_reference/imgref.cpp" -o "$OUT/imgref"
if command -v i686-w64-mingw32-gcc >/dev/null 2>&1; then
    i686-w64-mingw32-gcc -Os -s -o "$OUT/winclick.exe" \
        "$ROOT/tools/visual_reference/winclick.c" -luser32
    i686-w64-mingw32-gcc -Os -s -o "$OUT/winpress.exe" \
        "$ROOT/tools/visual_reference/winpress.c" -luser32
else
    echo "note: i686-w64-mingw32-gcc not found; skipped winclick.exe" >&2
fi
echo "visual reference helpers built in $OUT"
