#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/build-linux"
CFG="${CFG:-Release}"

export ROOT BUILD_DIR CFG
nix-shell -p pkgsCross.mingw32.buildPackages.gcc cmake ninja --run '
  set -e
  cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
       -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/toolchain-mingw32.cmake" \
       -DCMAKE_BUILD_TYPE="$CFG"
  cmake --build "$BUILD_DIR" --target sw_mp_starter
'

ls -la "$BUILD_DIR/sw_mp_starter.exe"

GAME_DIR="${GAME_DIR:-}"
if [[ -z "$GAME_DIR" ]]; then
    for d in \
        "$HOME/.local/share/Steam/steamapps/common/Star Wolves" \
        "$HOME/.steam/steam/steamapps/common/Star Wolves"; do
        if [[ -d "$d" ]]; then GAME_DIR="$d"; break; fi
    done
fi
if [[ -n "$GAME_DIR" && -d "$GAME_DIR" ]]; then
    cp -f "$BUILD_DIR/sw_mp_starter.exe" "$GAME_DIR/sw_mp_starter.exe"
    cp -rf "$ROOT/mod_data" "$GAME_DIR/"
    echo "Deployed to $GAME_DIR. Run with: scripts/run_linux.sh"
else
    echo "Game folder not found; copy $BUILD_DIR/sw_mp_starter.exe and mod_data next to StarWolves.exe."
fi
