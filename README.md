# SW-MP — Star Wolves Multiplayer Mod

Fan-made online multiplayer for **Star Wolves (2004)**: a C++20 x86 DLL (`sw_mp.dll`, injected via MinHook, networking via ENet) and a small starter (`sw_mp_starter.exe`) that launches the game with the DLL already loaded. The lobby lives inside the game: the main menu has a **Multiplayer** entry. The original `StarWolves.exe` and `Data.dat` are not modified.

> Target executable: `StarWolves.exe` with `TimeDateStamp=0x430EFB16`, `SizeOfImage=0x00312000` (Steam release). Other builds are not supported.

## Features
- Host / Join over direct IP (LAN, ZeroTier, Radmin, ...), 2 players, from the in-game Multiplayer menu.
- Native fleet editor: mothership and 6 pilots, hulls, paint, weapons and systems, auto-equip, live cost against the budget.
- Lobby in Polish or English, following the game language. Name, address, budget and fleet are remembered in `sw_mp.ini`.
- Partner status, ping, version check and chat. Leaving a match brings both players back to the lobby, still connected.
- Ready check and Start match for the host; the arena level is loaded on both sides before the fleets spawn.
- Modes: **CO-OP Pirate Waves** and **1v1 Custom Arena** with a shared credit budget (up to 10M Cr).
- Host-authoritative simulation: ship snapshots (20 Hz), orders, weapon/missile replay, special actions, shared pause/speed.
- Hangar sync: docking/undocking of fighters, loadout sync after the in-game Hangar closes.
- Shared co-op radar, loot/credit sharing, trade station ("Bastion-7") with a dock prompt.

## Build
Requirements: Windows, Visual Studio with the C++ x86/x64 tools, CMake.

```bat
scripts\build.bat                         :: Release, outputs build\sw_mp.dll and build\sw_mp_starter.exe
scripts\deploy.bat "C:\path\Star Wolves"  :: copies both plus mod_data\ next to StarWolves.exe
```

Linux / NixOS (cross-compile, Proton): `scripts/build_dll_linux.sh --deploy`, `scripts/build_linux.sh`, then `scripts/run_linux.sh`.

Dependencies (MinHook, ENet, miniz) are fetched by CMake.

## Usage
1. Copy `sw_mp_starter.exe`, `sw_mp.dll` and the `mod_data\` folder into the Star Wolves folder (next to `StarWolves.exe`).
2. Start `sw_mp_starter.exe`. It installs a newer release from GitHub if there is one (set `SW_MP_NO_UPDATE=1` to skip this), copies `mod_data\` into `DATA\`, starts the game and loads the mod.
3. In the game's main menu choose **Multiplayer**. One player clicks **Host game**, the other enters the host's IP and clicks **Join game** (default port `27015`).
4. Optionally open **Edit fleet**. The host picks the mode and the budget.
5. Both click **I am ready**, the host clicks **Start match**.

## Project layout
| Path | Contents |
| --- | --- |
| `src/hooks` | In-process hooks into the game (orders, damage, docking, menu and lobby screen) |
| `src/net` | Protocol, session state, ENet transport |
| `src/game` | Hangar catalog, budgets, auto-equip |
| `src/starter` | Starter executable: auto-updater, mod_data sync, game start, DLL injection |
| `src/ui` | Legacy Win32 hangar window |
| `mod_data/` | Loose `DATA\` overrides: main menu and lobby screens (`GUI/`), faction Mothership and pilot variant assets |
| `docs/` | Game internals, reverse-engineering notes, architecture |

## Disclaimer
Unofficial project, not affiliated with or endorsed by the authors or publishers of Star Wolves. You need your own legal copy of the game; `Data.dat` is not distributed here.

## License
MIT — see [LICENSE](LICENSE).
