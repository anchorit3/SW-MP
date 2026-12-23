#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
STARTER="$REPO_ROOT/build-linux/sw_mp_starter.exe"
MOD_DLL="$REPO_ROOT/build-linux-dll/sw_mp.dll"
DIST_DIR="$REPO_ROOT/dist"
VERSION_HEADER="$REPO_ROOT/src/core/Version.h"

SKIP_BUILD=0
SKIP_TESTS=0
for arg in "$@"; do
    case "$arg" in
        --skip-build) SKIP_BUILD=1 ;;
        --skip-tests) SKIP_TESTS=1 ;;
    esac
done

VERSION="$(grep -oE '"v?[0-9]+\.[0-9]+\.[0-9]+"' "$VERSION_HEADER" | head -n1 | tr -d '"v')"
if [[ -z "$VERSION" ]]; then
    MAJ="$(grep -E 'MAJOR' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    MIN="$(grep -E 'MINOR' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    PAT="$(grep -E 'PATCH' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    [[ -n "$MAJ" && -n "$MIN" && -n "$PAT" ]] && VERSION="$MAJ.$MIN.$PAT"
fi
TAG="v$VERSION"
echo "=== Preparing Linux Release $TAG ==="

if [[ $SKIP_BUILD -eq 0 ]]; then
    bash "$SCRIPT_DIR/build_linux.sh"
    bash "$SCRIPT_DIR/build_dll_linux.sh"
fi

if [[ $SKIP_TESTS -eq 0 ]]; then
    bash "$SCRIPT_DIR/test_smoke.sh"
fi

STAGE="$DIST_DIR/stage_${TAG}_linux"
ARCHIVE="$DIST_DIR/SW-MP-${TAG}-linux-x86.tar.gz"
rm -rf "$STAGE" "$ARCHIVE"
mkdir -p "$STAGE"

cp -f "$STARTER" "$MOD_DLL" "$STAGE/"
for doc in README.md LICENSE; do
    [[ -f "$REPO_ROOT/$doc" ]] && cp -f "$REPO_ROOT/$doc" "$STAGE/"
done
cp -r "$REPO_ROOT/mod_data" "$STAGE/mod_data"

tar -czf "$ARCHIVE" -C "$STAGE" .
rm -rf "$STAGE"

echo "Created archive: $ARCHIVE ($(du -h "$ARCHIVE" | cut -f1))"
