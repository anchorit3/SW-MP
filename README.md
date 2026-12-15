<div align="center">

# SW-MP — Star Wolves Multiplayer Mod

**Fan-made 2-player online Co-op & 1v1 multiplayer mod for Star Wolves (2004)**  
*C++20 x86 injected DLL (`sw_mp.dll` via MinHook + ENet UDP) paired with a modern WebView2 / Browser Hangar & Lobby Launcher (`sw_mp_launcher.exe`).*

[![Latest Release](https://img.shields.io/badge/release-v0.3.5-00b4d8?style=for-the-badge&logo=github)](https://github.com/anchorit3/SW-MP/releases/latest)
[![Protocol](https://img.shields.io/badge/ENet_Protocol-v17-2b9348?style=for-the-badge)](#how-it-works)
[![Platforms](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20(Wine%2FProton)-5e60ce?style=for-the-badge)](#quick-start-windows--linux--steam-proton)
[![Roadmap](https://img.shields.io/badge/roadmap-Story%20Campaign%20Co--op-f77f00?style=for-the-badge)](docs/ROADMAP.md)
[![License: MIT](https://img.shields.io/badge/license-MIT-gray?style=for-the-badge)](LICENSE)
[![Companion DX12+DXR](https://img.shields.io/badge/companion-StarWolvesDX11%20(DX12%2BDXR)-8338ec?style=for-the-badge)](https://github.com/anchorit3/StarWolvesDX11)

<br />

<img src="docs/images/coop_splitscreen.jpg" alt="Side-by-side 2-player Star Wolves Co-op session showing Player 1 and Player 2 Motherships in the same sector" width="900" />

*Live 2-player Co-op test session: Player 1 (custom faction Mothership, left) and Player 2 (player Mothership, right) operating simultaneously in the Corinth Sector near Bastion-7.*

</div>

> **Target Executable**: Original **`StarWolves.exe`** (`TimeDateStamp=0x430EFB16`, `SizeOfImage=0x00312000` — Steam release). Both `StarWolves.exe` and `DATA\Data.dat` remain completely untouched on disk.

---

## Visual Showcase

### Custom Faction Motherships & Player 2 (Variant B) Crew

In `CO-OP` and `1v1` matches, both players customize their Mothership and up to 6 fighters in the Hangar launcher — picking custom faction hull skins and distinct **Variant B** pilot portraits/voices so two identical ships or characters never collide in the same sector.

<div align="center">

<img src="docs/images/mothership_faction_skin.jpg" alt="Custom faction Mothership skin rendered in-game" width="680" />

</div>

#### Faction Mothership Skins (`assets/variants/` & `mod_data/`)

| Triada | Pirates | Patrol | Navy | INOCO | USS | Llanowar | Heretic |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| <img src="assets/variants/Mothership_tri.png" width="84" alt="Triada Mothership" /> | <img src="assets/variants/Mothership_pir.png" width="84" alt="Pirates Mothership" /> | <img src="assets/variants/Mothership_pat.png" width="84" alt="Patrol Mothership" /> | <img src="assets/variants/Mothership_nav.png" width="84" alt="Navy Mothership" /> | <img src="assets/variants/Mothership_ino.png" width="84" alt="INOCO Mothership" /> | <img src="assets/variants/Mothership_uss.png" width="84" alt="USS Mothership" /> | <img src="assets/variants/Mothership_lan.png" width="84" alt="Llanowar Mothership" /> | <img src="assets/variants/Mothership_heretic.png" width="84" alt="Heretic Mothership" /> |

#### Player 2 Pilot Variants (`*_b`)

| Hero | Ace | Astra | Corsair | El | Heretic | Phantom | Viper |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| <img src="assets/variants/Hero_b.png" width="64" alt="Hero Variant B" /> | <img src="assets/variants/Ace_b.png" width="64" alt="Ace Variant B" /> | <img src="assets/variants/Astra_b.png" width="64" alt="Astra Variant B" /> | <img src="assets/variants/Corsair_b.png" width="64" alt="Corsair Variant B" /> | <img src="assets/variants/El_b.png" width="64" alt="El Variant B" /> | <img src="assets/variants/Heretic_b.png" width="64" alt="Heretic Variant B" /> | <img src="assets/variants/Phantom_b.png" width="64" alt="Phantom Variant B" /> | <img src="assets/variants/Viper_b.png" width="64" alt="Viper Variant B" /> |

---

## How It Works

SW-MP uses a **Host-Authoritative + Mirrored Sides** architecture: each player runs Fleet 1/2 as their local `Player` side so 100% of native RTS controls (marquee selection, squad hotkeys, RMB tactical orders, hangar docking) work natively, while the Host simulates authoritative physics, AI, waves, combat, and state synchronization over ENet UDP.

```mermaid
flowchart LR
    ModData["mod_data/ -> DATA/ (Faction skins, Variant B, localized splash)"]
    Launcher["sw_mp_launcher.exe (WebView2 / Browser UI + Auto-Updater)"]
    Host["Host: StarWolves.exe + sw_mp.dll (Simulation & AI Authority)"]
    Net["ENet UDP (20 Hz snapshots, orders, flights, docking, combat, radar)"]
    Client["Client: StarWolves.exe + sw_mp.dll (Synced Fleet + Input Forwarding)"]

    ModData -->|"Auto-synced on launch"| Host
    ModData -->|"Auto-synced on launch"| Client
    Launcher -->|"DLL inject + match handoff"| Host
    Launcher -->|"DLL inject + match handoff"| Client
    Host <-->|"Protocol v17 (UDP :27015)"| Net
    Net <-->|"Protocol v17 (UDP :27015)"| Client
```

---

## Current Status — What Works vs. What's Missing (`v0.3.5`)

> Looking for what comes next? See the full **[Development Roadmap (`docs/ROADMAP.md`)](docs/ROADMAP.md)** *(in Polish)*.

| Implemented (`v0.3.5`) | Missing / Planned (`v0.4.x` -> `v1.0`) |
| --- | --- |
| **Lobby, Networking & Updates**: 2-player Host/Join over direct IP (LAN, ZeroTier, Radmin VPN), ENet `Protocol v17`, peer `SW-MP` + optional `StarWolvesDX11` version check, one-click GitHub Auto-Updater | **In-Game Menu & Mandatory Updater**: Pre-launch mandatory auto-updater (launching `StarWolves.exe` automatically) and moving lobby/fleet UI inside the game window |
| **Game Modes**: **CO-OP Pirate Waves** (Corinth Sector + Bastion-7 station) and **1v1 Custom Arena** with shared credit budget up to 10M Cr and Host-enforced budget/revision sync | **Story Campaign Co-op (Acts 1–4)**: Host Lua script authority (`triggers.script` / `functions.script`), generic world NetIDs, synced quests/dialogues/cutscenes, campaign economy scaling |
| **Fleet Builder Hangar**: Mothership + up to 6 fighters, 8 faction Mothership skins, 8 Variant B portraits + voice pitch shift, role-aware Auto-Equip, saved profile/fleet in `sw_mp.ini`, **PL / EN** UI | **Intermission & Co-op Save/Load**: Separate hangars/shops between campaign missions with partner fleet preview, **Ready for Mission** gate, and Host+Client co-op save files |
| **Tactical Sync (20 Hz)**: Authoritative ship transforms/HP, Move/Attack/Escort/AttackMissile orders, weapon & special action replay, shared active pause & speed (`1x`/`2x`/`4x`), smooth enemy waves | **Missing Orders & Stances**: Portal movement/entry (`CommandComeToPortal`), Round Patrol (`RoundPatrol`), wing combat stance sync (aggressive / defensive / hold missiles) |
| **Wings, Docking & HUD**: Bidirectional flight/wing sync (`TaskWingman` preservation), multi-ship wing docking & undocking (with blue docking arrows), bottom HUD portrait & right-side ally badge sync | **HUD Combat Details & Progression**: Client missile ammo counters, real special-ability charges/cooldowns, pilot XP/level-up perks, and escape pod ejection/recovery |
| **In-Game Hangar & Co-op Station**: Bastion-7 docking prompt, Hangar loadout/module sync after closing, shared Co-op radar & loot/credits, localized `mp_arena` screen (`PL`/`EN`), **Exit to lobby** in pause menu | **In-Mission Hull Trade & Network QoL**: Buying/swapping fighter hulls at Bastion-7 mid-mission, 20 Hz movement interpolation smoothing, in-game mission chat UI, non-VPN NAT punchthrough/relay, CI/CD |

---

## Roadmap — Toward Story Campaign Co-op

The long-term goal of `SW-MP` is full **2-player Story Campaign Co-op** in a **two independent fleets (2 Motherships)** model with Host-authoritative Lua scripting and balanced campaign economy.

For all tasks, engine addresses, and design decisions, read the full **[Project Roadmap (`docs/ROADMAP.md`)](docs/ROADMAP.md)** *(written in Polish)*.

| Stage | Target Version | Focus | Key Deliverable |
| --- | --- | --- | --- |
| **Stage 1** | `v0.4.x` | **MP Core 100% + UI Integration** *(2 parallel tracks)* | **Track A**: Portals (`CommandComeToPortal`), `RoundPatrol`, combat stances, HUD ammo/specials, XP/perks & escape pods, full Bastion-7 trade, splitting `MpHooks.cpp`<br>**Track B** *(2nd dev)*: Mandatory pre-launch Auto-Updater + moving launcher into the game window |
| **Stage 2** | `v0.5.0` | **Story Scripts & Economy** *(1-mission PoC)* | Generic world NetIDs replacing `MP_*` names, Host Lua script authority, quest/dialogue/cutscene replication, co-op loot & shop scaling |
| **Stage 3** | `v0.6.0` | **Campaign Loop, Portals & Save/Load** | Portal transitions between missions, separate `intermission` hangars with partner preview + Ready gate, Co-op Save/Load |
| **Stage 4** | `v0.7.0` | **Full Campaign (Acts 1–4 + Finals)** | Coverage across ~40 campaign missions (including no-mothership/tutorial missions) & 2-player difficulty scaling |
| **Stage 5** | `v0.8`–`v1.0` | **UX Polish, CI/CD & Relay** | 3D tactical pings, post-match stats, saved fleet presets, GitHub Actions release builds, optional non-VPN relay |

---

## Changelog (Recent Releases)

Full binaries and release notes are published on **[GitHub Releases](https://github.com/anchorit3/SW-MP/releases)**.

- **`v0.3.5`** — Added Polish (`CP1250`) and English `mp_arena.loc` mission strings, replaced mismatched loading splash (`LoadingWindow3` -> `level_3_01.dds` `LoadingWindow2`), and added byte-level asset comparison in `InstallModDataToGameDir` so same-size updates overwrite cleanly.
- **`v0.3.4`** — Fixed bidirectional wing/flight sync (`TaskWingman` formation preservation), full multi-ship wing docking with blue docking arrows, Client bottom HUD portrait refresh after docking, and bidirectional right-side ally contact badges & visibility.
- **`v0.3.3`** — Enforced Host hangar budget cap and revision sync during fleet updates; fixed MSVC `NOMINMAX` build compatibility.
- **`v0.3.2`** — Isolated Fleet 2 AI when idle/holding, persisted player nickname and squad setup in `sw_mp.ini`, added Variant B pilot voice pitch hook, and introduced `mp_arena` loading splash & precache assets.
- **`v0.3.1`** — Batched `MH_EnableHook` for faster Wine/Proton startup, split 6-fighter flights cleanly, and added DLL build version logging.
- **`v0.3.0`** — Added peer version verification (`MsgHello`) and one-click GitHub Auto-Updater for both `SW-MP` and the companion [`StarWolvesDX11`](https://github.com/anchorit3/StarWolvesDX11) renderer.
- **`v0.2.0` – `v0.2.2`** — Removed hardcoded developer paths, added `GameLocator` auto-discovery, automatic Wine/Proton localhost browser UI fallback, dynamic `WebView2Loader.dll` loading, bundled `mod_data/`, and loader-lock-safe DLL injection.
- **`v0.1.0`** — Initial release (`sw_mp.dll` + WebView2 launcher, Host/Client ENet sync, CO-OP Pirate Waves & 1v1 Arena).

---

## Quick Start (Windows & Linux / Steam Proton)

### Windows
1. Download the latest release ZIP (`SW-MP-v0.3.5-win-x86.zip`) from **[Releases](https://github.com/anchorit3/SW-MP/releases/latest)** and extract it.
2. Run **`sw_mp_launcher.exe`**:
   - **Auto-Locator**: Searches `sw_mp.ini`, the launcher folder, Steam Registry / `libraryfolders.vdf`, and common drives for `StarWolves.exe`. If needed, click **LOCATE EXE** / **BROWSE...** (or pass `--game "<path>\StarWolves.exe"`).
   - **Auto Asset Sync**: On startup, the launcher syncs custom Mothership skins, Variant B portraits, and localized `mp_arena` files from `mod_data\` into `<Star Wolves>\DATA\` without modifying `Data.dat`.
   - **UI Fallback**: Uses embedded Microsoft Edge WebView2 automatically when available (`WebView2Loader.dll` is loaded dynamically), and seamlessly falls back to a local browser UI if not.
3. One player **Hosts** (default UDP port `27015`, LAN / ZeroTier / Radmin VPN), the other **Joins** by IP. Configure your fleet in the Hangar, both click **Ready**, and the Host launches the mission.

### Linux (Wine / Steam Proton)
- Extract the Windows release archive next to `StarWolves.exe` and start via **[`scripts/run_linux.sh`](scripts/run_linux.sh)** (uses your Steam Proton prefix for AppID `46270` and NixOS/i686 runtime libraries when present):
  ```bash
  ./scripts/run_linux.sh
  ```
- Under Wine/Proton, `sw_mp_launcher.exe` automatically detects `ntdll!wine_get_version`, hosts a local web UI on `127.0.0.1:<port>`, and opens it in your Linux browser alongside a compact control window.
- Optional companion renderer: SW-MP is tested alongside **[`StarWolvesDX11`](https://github.com/anchorit3/StarWolvesDX11)** (DX12 + DXR remaster mod); set `VSync=1` if experiencing Wine window-focus stalls.

---

## Build & Testing

### Windows (MSVC x86 — `sw_mp.dll` + `sw_mp_launcher.exe`)
Requirements: Windows, Visual Studio with **C++ x86/x64 tools**, CMake (dependencies MinHook, ENet, miniz, WebView2 SDK headers are fetched by CMake).

```bat
scripts\build.bat                         :: Build Release into build\ (sw_mp.dll, sw_mp_launcher.exe, mod_data\)
scripts\launch_dual_test.bat              :: Launch two local instances on 127.0.0.1:27015
powershell -File scripts\test_smoke.ps1   :: Run PE & launcher browser/asset smoke tests
powershell -File scripts\release.ps1      :: Build, smoke test, and package dist\SW-MP-vX.Y.Z-win-x86.zip
```

### Linux Launcher Cross-Compile (MinGW-w64 i686)
`sw_mp.dll` uses MSVC `__try/__except` SEH guards and is built on Windows, while the launcher can be cross-compiled on Linux:

```bash
./scripts/build_linux.sh
```

---

## Project Layout & Documentation

| Path | Contents |
| --- | --- |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | 5-stage development roadmap toward full Story Campaign Co-op *(in Polish)* |
| [`docs/AI_KNOWLEDGE_BASE.md`](docs/AI_KNOWLEDGE_BASE.md) | Consolidated engineering history, protocol specs, Wine/Proton & gameplay findings |
| [`docs/RE_MAP.md`](docs/RE_MAP.md) | Verified `StarWolves.exe` reverse-engineering map & engine addresses |
| [`DESIGN.md`](DESIGN.md), [`AGENTS.md`](AGENTS.md) | Core architecture notes and contributor/AI invariants |
| `src/hooks/` | In-process MinHook hooks (`MpHooks.cpp`: orders, flights, docking, HUD, combat, arena) |
| `src/net/` | ENet transport, `Protocol.h` (v17), session state, match handoff |
| `src/game/` | Hangar catalog, role-aware auto-equip, shared budget calculations |
| `src/launcher/` | Launcher (`sw_mp_launcher.exe`), dynamic WebView2 + HTTP browser fallback, `GameLocator`, GitHub `Updater` |
| `ui/`, `lang/`, `assets/` | Launcher HTML/JS/CSS front-end, `PL`/`EN` strings, faction & Variant B PNG assets |
| `mod_data/` | Custom faction Mothership `.IMD`/`.dds`, `Pilots.xml`, `Carcasses.xml`, `mp_arena` splash & localization |
| `scripts/` | Windows MSVC build/release/smoke scripts and Linux MinGW + Steam Proton scripts |

---

## Disclaimer

Unofficial fan-made project, not affiliated with or endorsed by the authors or publishers of *Star Wolves*. You must own a legal copy of the game; `Data.dat` is not distributed in this repository.

## License

MIT — see [LICENSE](LICENSE).
