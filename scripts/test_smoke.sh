#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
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

for artifact in build-linux/sw_mp_starter.exe build-linux-dll/sw_mp.dll; do
    if [[ ! -f "$REPO_ROOT/$artifact" ]]; then
        echo "ERROR: Missing build artifact $artifact" >&2
        exit 1
    fi
    if [[ "$(od -An -tx2 -j "$(( $(od -An -tu4 -j 60 -N 4 "$REPO_ROOT/$artifact") + 4 ))" -N 2 "$REPO_ROOT/$artifact" | tr -d ' ')" != "014c" ]]; then
        echo "ERROR: $artifact is not a 32-bit x86 binary" >&2
        exit 1
    fi
done

if ! grep -aq "v$VERSION" "$REPO_ROOT/build-linux-dll/sw_mp.dll"; then
    echo "ERROR: sw_mp.dll was not built from v$VERSION" >&2
    exit 1
fi

echo "=== All Linux Smoke Tests PASSED for v$VERSION ==="
