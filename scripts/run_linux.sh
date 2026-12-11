#!/usr/bin/env bash
#
# run_linux.sh — run the StarWolvesMP launcher under Steam Proton.
#
# The launcher (sw_mp_launcher.exe) and the mod (sw_mp.dll) are Win32 binaries
# that live next to StarWolves.exe. This script starts the launcher using the
# same Proton prefix Steam uses for Star Wolves (App ID 46270), so WebView2 and
# the in-process DLL injection behave exactly as they do under native Windows.
#
# Usage:
#   scripts/run_linux.sh
#   scripts/run_linux.sh --role host --name Player1 --port 27015
#   scripts/run_linux.sh --role join --name Player2 --ip 127.0.0.1 --port 27015
#
# Any extra arguments are forwarded to sw_mp_launcher.exe, so the two-instance
# localhost test is just two shells:
#   #1  scripts/run_linux.sh --role host --name Player1 --port 27015
#   #2  scripts/run_linux.sh --role join --name Player2 --ip 127.0.0.1 --port 27015
#
# Optional overrides:
#   STEAM_ROOT   Steam library root        (default: auto-detect)
#   GAME_DIR     Star Wolves install dir   (default: $STEAM_ROOT/steamapps/common/Star Wolves)
#   PROTON_DIR   Proton install dir        (default: auto-detect)
#   APPID        Steam app id for the game (default: 46270)

set -euo pipefail

# --- Locate Steam -----------------------------------------------------------
STEAM_DIR="${STEAM_ROOT:-}"
if [[ -z "$STEAM_DIR" ]]; then
    for d in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.steam/root"; do
        if [[ -d "$d" ]]; then
            STEAM_DIR="$d"
            break
        fi
    done
fi
if [[ -z "$STEAM_DIR" ]]; then
    echo "[run_linux] ERROR: Steam not found — set STEAM_ROOT." >&2
    exit 1
fi

# --- Game + launcher paths --------------------------------------------------
GAME_DIR="${GAME_DIR:-$STEAM_DIR/steamapps/common/Star Wolves}"
APPID="${APPID:-46270}"
LAUNCHER="$GAME_DIR/sw_mp_launcher.exe"
USE_STARTER=0
if [[ "${1:-}" == "--starter" ]]; then
    USE_STARTER=1
    LAUNCHER="$GAME_DIR/sw_mp_starter.exe"
    shift
fi

for f in "$LAUNCHER" "$GAME_DIR/sw_mp.dll" "$GAME_DIR/StarWolves.exe"; do
    if [[ ! -f "$f" ]]; then
        echo "[run_linux] ERROR: missing $f" >&2
        exit 1
    fi
done

# --- Pick a Proton ----------------------------------------------------------
PROTON=""
if [[ -n "${PROTON_DIR:-}" && -x "$PROTON_DIR/proton" ]]; then
    PROTON="$PROTON_DIR/proton"
fi
if [[ -z "$PROTON" ]]; then
    for name in "Proton 11.0" "Proton - Experimental"; do
        if [[ -x "$STEAM_DIR/steamapps/common/$name/proton" ]]; then
            PROTON="$STEAM_DIR/steamapps/common/$name/proton"
            break
        fi
    done
fi
if [[ -z "$PROTON" ]]; then
    for p in "$STEAM_DIR"/steamapps/common/Proton*/proton \
             "$STEAM_DIR"/compatibilitytools.d/*/proton \
             "$HOME/.steam/root/compatibilitytools.d/"*/proton; do
        if [[ -x "$p" ]]; then
            PROTON="$p"
            break
        fi
    done
fi
if [[ -z "$PROTON" ]]; then
    echo "[run_linux] ERROR: no Proton installation found — set PROTON_DIR." >&2
    exit 1
fi

# --- Steam prefix (shared with the game's Steam entry) ----------------------
COMPATDATA="$STEAM_DIR/steamapps/compatdata/$APPID"
PFX="$COMPATDATA/pfx"
mkdir -p "$COMPATDATA"

# --- Steam client install path (optional Proton bookkeeping) ----------------
STEAM_CLIENT="${STEAM_COMPAT_CLIENT_INSTALL_PATH:-}"
if [[ -z "$STEAM_CLIENT" ]]; then
    for d in "$HOME/.steam/steam" "$HOME/.steam/root"; do
        if [[ -d "$d" ]]; then
            STEAM_CLIENT="$d"
            break
        fi
    done
fi

# --- Translate a Unix path to a Windows path --------------------------------
# Wine always maps Z: -> / in every prefix, so absolute Z:\ paths are the most
# robust way for the launcher to reach game files. (Custom drive letters like
# S: can be reset by Proton's prefix management and then silently break asset
# loading, so we avoid depending on them.)
win_path() {
    local unixp="$1"
    printf 'Z:%s' "${unixp//\//\\}"
}
WIN_GAME_DIR="$(win_path "$GAME_DIR")"
WIN_GAME_EXE="$WIN_GAME_DIR\\StarWolves.exe"
WIN_DLL="$WIN_GAME_DIR\\sw_mp.dll"

echo "[run_linux] Proton:   $PROTON"
echo "[run_linux] Launcher: $LAUNCHER"
echo "[run_linux] Game:     $WIN_GAME_EXE"
echo "[run_linux] Mod DLL:  $WIN_DLL"
echo "[run_linux] Prefix:   $PFX"

# --- Launch ----------------------------------------------------------------
export STEAM_COMPAT_DATA_PATH="$COMPATDATA"
[[ -n "$STEAM_CLIENT" ]] && export STEAM_COMPAT_CLIENT_INSTALL_PATH="$STEAM_CLIENT"

export SteamGameId="${SteamGameId:-46270}"
export SteamAppId="${SteamAppId:-46270}"
# Wine/Proton debug tracing is very slow (+seh/+unwind logs ~25 lines per
# exception, and the game raises dozens per second). Opt in with PROTON_LOG=1.
export PROTON_LOG="${PROTON_LOG:-0}"
export PROTON_LOG_DIR="${PROTON_LOG_DIR:-$HOME}"


# On NixOS, Proton runs real 32-bit Wine processes, but steam-run ships no
# 32-bit FreeType. Wine then has no fonts and every WebView2 label renders blank
# ("Wine cannot find the FreeType font library"). Add the i686 builds from Nix.
# The same applies to audio: winepulse/winealsa need 32-bit libpulse, libasound
# and libudev, otherwise Wine has no sound driver and the game crashes on a null
# sound object right after InitApplication (EnterCriticalSection on 0xF8).
# 64-bit processes skip wrong-class libraries, so this is safe to set globally.
SW_LDPATH=""
if command -v nix-build >/dev/null 2>&1; then
    for attr in pkgsi686Linux.freetype.out pkgsi686Linux.fontconfig.lib \
                 pkgsi686Linux.libpulseaudio.out pkgsi686Linux.alsa-lib.out pkgsi686Linux.systemdLibs.out; do
        p="$(nix-build '<nixpkgs>' -A "$attr" --no-out-link 2>/dev/null || true)"
        [[ -n "$p" && -d "$p/lib" ]] && SW_LDPATH="${SW_LDPATH:+$SW_LDPATH:}$p/lib"
    done
fi
SW_ENVX="${SW_ENVX:-} ${SW_LDPATH:+LD_LIBRARY_PATH=$SW_LDPATH}"

# The Proton script is Python (shebang: #!/usr/bin/env python3). On NixOS
# python3 is not on the interactive PATH, so run through steam-run (the same
# FHS environment the Steam client itself uses) when python3 is missing.
if [[ "$USE_STARTER" == "1" ]]; then
    set --
fi

if command -v python3 >/dev/null 2>&1; then
    exec "$PROTON" run "$LAUNCHER" \
        --game "$WIN_GAME_EXE" \
        --dll  "$WIN_DLL" \
        "$@"
elif command -v steam-run >/dev/null 2>&1; then
    exec steam-run env ${SW_ENVX} "$PROTON" run "$LAUNCHER" \
        --game "$WIN_GAME_EXE" \
        --dll  "$WIN_DLL" \
        "$@"
else
    echo "[run_linux] ERROR: python3 not found — Proton needs it." >&2
    echo "           Install python3 or run through 'steam-run' / 'nix-shell -p python3'." >&2
    exit 1
fi