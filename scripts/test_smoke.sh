#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${1:-$REPO_ROOT/build_linux}"
VERSION_HEADER="$REPO_ROOT/src/core/Version.h"

VERSION="$(grep -oE '"v?[0-9]+\.[0-9]+\.[0-9]+"' "$VERSION_HEADER" | head -n1 | tr -d '"v')"
if [[ -z "$VERSION" ]]; then
    MAJ="$(grep -E 'MAJOR' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    MIN="$(grep -E 'MINOR' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    PAT="$(grep -E 'PATCH' "$VERSION_HEADER" | grep -oE '[0-9]+' | head -n1)"
    [[ -n "$MAJ" && -n "$MIN" && -n "$PAT" ]] && VERSION="$MAJ.$MIN.$PAT"
fi
if [[ -z "$VERSION" ]]; then
    echo "ERROR: Could not parse version from $VERSION_HEADER" >&2
    exit 1
fi

echo "=== Running SW-MP v$VERSION Smoke Tests (Linux) ==="

# 1. Verify required artifacts exist
for f in sw_mp.dll sw_mp_launcher; do
    if [[ ! -f "$BUILD_DIR/$f" && ! -f "$BUILD_DIR/$f.exe" ]]; then
        echo "ERROR: Missing build artifact $f in $BUILD_DIR" >&2
        exit 1
    fi
done

# 2. Dual-launcher handshake test (if native or Wine launcher is present)
LAUNCHER=""
if [[ -x "$BUILD_DIR/sw_mp_launcher" ]]; then
    LAUNCHER="$BUILD_DIR/sw_mp_launcher"
elif [[ -f "$BUILD_DIR/sw_mp_launcher.exe" ]] && command -v wine >/dev/null 2>&1; then
    LAUNCHER="wine $BUILD_DIR/sw_mp_launcher.exe"
fi

if [[ -n "$LAUNCHER" ]]; then
    $LAUNCHER --role host --name Player1 --port 27025 >/dev/null 2>&1 &
    PID1=$!
    sleep 0.7
    $LAUNCHER --role join --name Player2 --ip 127.0.0.1 --port 27025 --delay 500 >/dev/null 2>&1 &
    PID2=$!

    sleep 4
    STATUS=0
    if ! kill -0 "$PID1" 2>/dev/null || ! kill -0 "$PID2" 2>/dev/null; then
        echo "ERROR: One of the launcher instances exited prematurely!" >&2
        STATUS=1
    fi

    kill -TERM "$PID1" "$PID2" 2>/dev/null || true
    wait "$PID1" "$PID2" 2>/dev/null || true
    rm -f "$BUILD_DIR"/sw_mp_*.log

    if [[ $STATUS -ne 0 ]]; then
        exit $STATUS
    fi
    echo "DualTest: PASSED (v$VERSION)"
else
    echo "WARN: Launcher binary not executable/Wine unavailable, skipped runtime handshake."
fi

echo "=== All Linux Smoke Tests PASSED for v$VERSION ==="