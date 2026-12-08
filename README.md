# SW-MP — Star Wolves Multiplayer Mod

Fan-made online multiplayer for **Star Wolves (2004)**: a C++20 x86 DLL (`sw_mp.dll`, injected via MinHook, networking via ENet) plus a WebView2 launcher (`sw_mp_launcher.exe`) with lobby, fleet builder and match hand-off. The original `StarWolves.exe` is not modified.

> Target executable: `StarWolves.exe` with `TimeDateStamp=0x430EFB16`, `SizeOfImage=0x00312000` (Steam release). Other builds are not supported.

## Features
- Host / Join over direct IP (LAN, ZeroTier, Radmin, ...), 2 players.
- Modes: **CO-OP Pirate Waves** and **1v1 Custom Arena** with a shared credit budget (up to 10M Cr).
- Fleet builder: Mothership + up to 6 fighters, pilots, hull skins per faction, pilot portrait variants, role-aware Auto-Equip and budget-scaled starter squads.
- Host-authoritative simulation: ship snapshots (20 Hz), orders, weapon/missile replay, special actions, shared pause/speed.
- Hangar sync: docking/undocking of fighters, loadout sync after the in-game Hangar closes.
- Shared co-op radar, loot/credit sharing, trade station ("Bastion-7") with a dock prompt, "Exit to lobby" in the in-game menu.
- UI languages: Polish and English (`lang/`).

## Build
Requirements: Windows, Visual Studio with the C++ x86/x64 tools, CMake, WebView2 runtime.

```bat
scripts\build.bat            :: Release, outputs build\sw_mp.dll and build\sw_mp_launcher.exe
scripts\launch_dual_test.bat :: two local instances on 127.0.0.1 for testing
```

Dependencies (MinHook, ENet, miniz) are fetched by CMake.

## Usage
1. Build (or take the binaries) and start `sw_mp_launcher.exe`; point it to your `StarWolves.exe`.
2. One player hosts, the other joins by IP (default port `27015`).
3. Pick mode and budget, build the fleet, press Ready, host launches the mission.

## Project layout
| Path | Contents |
| --- | --- |
| `src/hooks` | In-process hooks into the game (orders, damage, docking, UI) |
| `src/net` | Protocol, session state, ENet transport |
| `src/game` | Hangar catalog, budgets, auto-equip |
| `src/launcher`, `src/ui` | Launcher / WebView2 host and legacy Win32 hangar |
| `ui/` | Launcher front-end (HTML/JS/CSS) |
| `lang/`, `assets/` | Localization and portrait/mothership variant art |
| `docs/RE_MAP.md`, `DESIGN.md` | Reverse-engineering notes and architecture |

## Disclaimer
Unofficial project, not affiliated with or endorsed by the authors or publishers of Star Wolves. You need your own legal copy of the game; no game assets are distributed here.

## License
MIT — see [LICENSE](LICENSE).
