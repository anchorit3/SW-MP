#!/usr/bin/env bash
#
# build_linux.sh — cross-compile sw_mp_launcher.exe with MinGW-w64 (i686) and
# deploy it next to StarWolves.exe for scripts/run_linux.sh.
#
# Builds only the launcher. The injected mod (sw_mp.dll) uses MSVC __try/__except
# SEH, which stock MinGW cannot compile, so sw_mp.dll is still built on Windows.
#
# Overrides:
#   GAME_DIR   Star Wolves install dir (default: auto-detect)
#   CFG        CMake build type (default: Release)

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/build-linux"
CFG="${CFG:-Release}"

echo "=== Cross-compiling sw_mp_launcher.exe (MinGW-w64 i686, $CFG) ==="

export ROOT BUILD_DIR CFG
nix-shell -p pkgsCross.mingw32.buildPackages.gcc cmake ninja --run '
  set -e
  cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
       -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/toolchain-mingw32.cmake" \
       -DCMAKE_BUILD_TYPE="$CFG"
  cmake --build "$BUILD_DIR" --target sw_mp_launcher sw_mp_starter
'

echo ""
echo "=== Build output ==="
ls -la "$BUILD_DIR/sw_mp_launcher.exe" "$BUILD_DIR/sw_mp_starter.exe" "$BUILD_DIR/WebView2Loader.dll"

# --- Deploy to the game folder (so run_linux.sh picks it up) ---------------
GAME_DIR="${GAME_DIR:-}"
if [[ -z "$GAME_DIR" ]]; then
    for d in \
        "$HOME/.local/share/Steam/steamapps/common/Star Wolves" \
        "$HOME/.steam/steam/steamapps/common/Star Wolves"; do
        if [[ -d "$d" ]]; then GAME_DIR="$d"; break; fi
    done
fi
if [[ -n "$GAME_DIR" && -d "$GAME_DIR" ]]; then
    echo "=== Deploying to $GAME_DIR ==="
    cp -f "$BUILD_DIR/sw_mp_launcher.exe" "$GAME_DIR/sw_mp_launcher.exe"
    cp -f "$BUILD_DIR/sw_mp_starter.exe" "$GAME_DIR/sw_mp_starter.exe"
    cp -f "$BUILD_DIR/WebView2Loader.dll"  "$GAME_DIR/WebView2Loader.dll"
    cp -rf "$ROOT/mod_data" "$GAME_DIR/"
    for sub in lang ui assets; do
        [[ -d "$BUILD_DIR/$sub" ]] && cp -rf "$BUILD_DIR/$sub" "$GAME_DIR/"
    done
    echo "Deployed. Run with: scripts/run_linux.sh"
else
    echo "Game folder not found; deploy $BUILD_DIR/sw_mp_launcher.exe manually."
fi