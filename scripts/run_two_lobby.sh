#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'TEXT'
Opens two Star Wolves windows in the main menu, for testing the Multiplayer lobby by hand.

  scripts/run_two_lobby.sh           deploy the current build and start both windows
  scripts/run_two_lobby.sh --build   rebuild first
  scripts/run_two_lobby.sh --stop    close these two windows only

Runs on separate copies of the game, so the Steam install and its saves stay untouched.
Overrides: SW_COPIES (where the copies live), STEAM_ROOT, SOURCE_GAME.
TEXT
}

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STEAM="${STEAM_ROOT:-$HOME/.local/share/Steam}"
SOURCE_GAME="${SOURCE_GAME:-$STEAM/steamapps/common/Star Wolves}"
SOURCE_PREFIX="$STEAM/steamapps/compatdata/46270"
COPIES="${SW_COPIES:-${XDG_CACHE_HOME:-$HOME/.cache}/sw-lobby-test}"
DLL="$ROOT/build-linux-dll/sw_mp.dll"
STARTER="$ROOT/build-linux/sw_mp_starter.exe"

declare -A HOME_OF=([host]="$COPIES" [client]="$COPIES/client")

game_pids() {
    local pid
    for pid in $(pgrep -x 'StarWolves.exe|sw_mp_starter.e' || true); do
        case "$(readlink "/proc/$pid/cwd" 2>/dev/null || true)" in
            "$COPIES/game" | "$COPIES/client/game") echo "$pid" ;;
        esac
    done
}

stop_copies() {
    local pids
    pids="$(game_pids)"
    [[ -z "$pids" ]] && return 0
    kill -9 $pids 2>/dev/null || true
    sleep 1
}

make_copy() {
    local home="${HOME_OF[$1]}"
    if [[ ! -f "$home/game/StarWolves.exe" ]]; then
        [[ -f "$SOURCE_GAME/StarWolves.exe" ]] || { echo "[two] game not found in $SOURCE_GAME" >&2; exit 1; }
        echo "[two] copying the game for $1"
        mkdir -p "$home/game"
        cp -a --reflink=auto "$SOURCE_GAME/." "$home/game/"
        [[ ! -d "$home/game/DATA/Video" ]] || mv "$home/game/DATA/Video" "$home/game/DATA/Video.off"
    fi
    if [[ ! -d "$home/compatdata/46270/pfx" && -d "$SOURCE_PREFIX/pfx" ]]; then
        echo "[two] copying the Proton prefix for $1"
        mkdir -p "$home/compatdata"
        cp -a --reflink=auto "$SOURCE_PREFIX" "$home/compatdata/"
    fi
}

deploy() {
    local game="${HOME_OF[$1]}/game"
    cp "$DLL" "$STARTER" "$game/"
    rm -rf "$game/mod_data"
    cp -a "$ROOT/mod_data" "$game/"
    rm -f "$game"/sw_mp_[0-9]*.log
}

start_copy() {
    local home="${HOME_OF[$1]}"
    (
        cd "$home/game"
        GAME_DIR="$home/game" COMPATDATA="$home/compatdata/46270" SW_MP_NO_UPDATE=1 \
            setsid nohup "$ROOT/scripts/run_linux.sh" > "$home/$1.out" 2>&1 < /dev/null &
    )
}

wait_for_menu() {
    local game="${HOME_OF[$1]}/game"
    for _ in $(seq 120); do
        grep -qs "'Multiplayer' item attached" "$game"/sw_mp_[0-9]*.log && { echo "[two] $1 is in the main menu"; return 0; }
        sleep 0.5
    done
    echo "[two] $1 did not reach the main menu in 60 s; click its window or press Esc, output: ${HOME_OF[$1]}/$1.out" >&2
}

place_windows() {
    command -v hyprctl >/dev/null && [[ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ]] || return 0
    local role pid window x=60
    for role in host client; do
        for pid in $(game_pids); do
            [[ "$(readlink "/proc/$pid/cwd")" == "${HOME_OF[$role]}/game" ]] || continue
            window="$(hyprctl clients | awk -v pid="$pid" '$1 == "Window" { id = $2 } $1 == "pid:" && $2 == pid { print id }')"
            [[ -n "$window" ]] || continue
            hyprland "hl.dsp.window.float({action=\"enable\",window=\"address:0x$window\"})"
            hyprland "hl.dsp.window.move({workspace=\"name:lobby\",follow=false,window=\"address:0x$window\"})"
            hyprland "hl.dsp.window.resize({x=1600,y=900,window=\"address:0x$window\"})"
            hyprland "hl.dsp.window.move({x=$x,y=200,window=\"address:0x$window\"})"
            x=$((x + 1660))
        done
    done
    hyprland "hl.dsp.focus({workspace=\"name:lobby\"})"
}

leave_workspace() {
    command -v hyprctl >/dev/null && [[ "$(hyprctl activeworkspace 2>/dev/null)" == "workspace lobby "* ]] || return 0
    hyprland "hl.dsp.focus({workspace=\"previous\"})"
}

hyprland() {
    local answer
    answer="$(hyprctl dispatch "$1")"
    [[ "$answer" == ok ]] || echo "[two] window placement failed: $answer" >&2
}

build=0
case "${1:-}" in
    "") ;;
    --build) build=1 ;;
    --stop) stop_copies; leave_workspace; exit 0 ;;
    -h | --help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
esac

stop_copies
make_copy host
make_copy client
if [[ $build == 1 || ! -f "$DLL" ]]; then "$ROOT/scripts/build_dll_linux.sh"; fi
if [[ $build == 1 || ! -f "$STARTER" ]]; then GAME_DIR="$COPIES/game" "$ROOT/scripts/build_linux.sh"; fi

for role in host client; do
    deploy "$role"
    start_copy "$role"
    wait_for_menu "$role"
done
place_windows
echo "[two] First window: Multiplayer, Host. Second window: Multiplayer, Join with 127.0.0.1."
echo "[two] Close both with: scripts/run_two_lobby.sh --stop"
