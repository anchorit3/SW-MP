#!/usr/bin/env bash
# Cross-compile sw_mp.dll on Linux/NixOS with clang-cl + MSVC SDK (xwin).
# Output: build-linux-dll/sw_mp.dll. Pass --deploy to copy it to the game folder.
#
# Why not MinGW: the mod uses MSVC SEH (__try/__except) which clang cannot
# compile for i686-mingw. See scripts/toolchain-clang-cl.cmake.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
BUILD="$ROOT/build-linux-dll"
DEPS="$ROOT/build-linux/_deps"   # reuse deps fetched by build_linux.sh (optional)
export XWIN_SDK="${XWIN_SDK:-$HOME/.cache/xwin/sdk}"

if [[ -z "${SW_IN_NIX_SHELL:-}" ]]; then
    export SW_IN_NIX_SHELL=1
    exec nix-shell -p llvmPackages.clang llvmPackages.lld llvmPackages.llvm cmake ninja xwin \
        --run "bash '$0' $*"
fi

if [[ ! -d "$XWIN_SDK/crt/lib/x86" ]]; then
    echo "[xwin] fetching MSVC CRT + Windows SDK 10.0.22621 into $XWIN_SDK (~120 MB download)"
    echo "[xwin] by running this you accept the Microsoft license terms"
    xwin --accept-license --arch x86 --sdk-version 10.0.22621 \
         --cache-dir "$(dirname "$XWIN_SDK")/dl" splat --output "$XWIN_SDK"
fi

fc=()
for n in minhook enet miniz; do
    [[ -d "$DEPS/$n-src" ]] && fc+=("-DFETCHCONTENT_SOURCE_DIR_${n^^}=$DEPS/$n-src")
done

cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/toolchain-clang-cl.cmake" \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON "${fc[@]}"
cmake --build "$BUILD" --target sw_mp

ls -l "$BUILD/sw_mp.dll"
if [[ "${1:-}" == "--deploy" ]]; then
    GAME="${SW_GAME_DIR:-$HOME/.local/share/Steam/steamapps/common/Star Wolves}"
    cp -n "$GAME/sw_mp.dll" "$GAME/sw_mp.dll.bak-prebuilt" 2>/dev/null || true
    cp "$BUILD/sw_mp.dll" "$GAME/sw_mp.dll"
    cp -rf "$ROOT/mod_data" "$GAME/"
    echo "Deployed to $GAME"
fi
