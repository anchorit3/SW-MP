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
Requirements: Windows, Visual Studio with the C++ x86/x64 tools, CMake.

```bat
scripts\build.bat            :: Release, outputs build\sw_mp.dll, build\sw_mp_launcher.exe, mod_data\
scripts\launch_dual_test.bat :: two local instances on 127.0.0.1 for testing
```

Dependencies (MinHook, ENet, miniz, WebView2 SDK headers) are fetched by CMake.

## Usage (Windows & Linux / Wine / Steam Proton)
1. Extract the release archive and start `sw_mp_launcher.exe`.
   - **Auto-detection**: The launcher searches `sw_mp.ini`, its own folder, Steam Registry / `libraryfolders.vdf`, common GOG/SteamLibrary drives, and Wine/Proton `Z:\home\...\Steam` folders for `StarWolves.exe`.
   - If `StarWolves.exe` is in a custom folder, click **LOCATE EXE** / **BROWSE...** in the UI (or pass `--game "<path>\StarWolves.exe"`). The path is saved to `sw_mp.ini`.
   - **Custom Mod Assets**: On startup (and whenever you select `StarWolves.exe`), the launcher automatically installs custom faction mothership skins/models and Hero Variant B files from `mod_data\` into `<Star Wolves>\DATA\` without modifying `Data.dat`.
2. **Windows**: Uses embedded Microsoft Edge WebView2 (`WebView2Loader.dll` is loaded dynamically, never required at startup). If WebView2 is unavailable, it seamlessly falls back to browser mode.
3. **Linux (Wine / Proton)**: Automatically detects Wine (`ntdll!wine_get_version`) or `--browser`, starts a local `127.0.0.1:<port>` web UI server, and opens the launcher in your browser with a compact control window for copying the URL or browsing to `StarWolves.exe`.
4. One player hosts, the other joins by IP (default port `27015`). Pick mode and budget, build the fleet, press Ready, host launches the mission.

## Project layout
| Path | Contents |
| --- | --- |
| `src/hooks` | In-process hooks into the game (orders, damage, docking, UI) |
| `src/net` | Protocol, session state, ENet transport |
| `src/game` | Hangar catalog, budgets, auto-equip |
| `src/launcher`, `src/ui` | Launcher (dynamic WebView2 + Wine browser fallback, game auto-locator) and legacy Win32 hangar |
| `ui/` | Launcher front-end (HTML/JS/CSS) |
| `lang/`, `assets/` | Localization and portrait/mothership variant art |
| `mod_data/` | Custom faction Mothership & pilot variant assets synced into `DATA\` |
| `docs/RE_MAP.md`, `DESIGN.md` | Reverse-engineering notes and architecture |

## Disclaimer
Unofficial project, not affiliated with or endorsed by the authors or publishers of Star Wolves. You need your own legal copy of the game; `Data.dat` is not distributed here.

## License
MIT — see [LICENSE](LICENSE).
