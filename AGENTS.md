# AGENTS.md — StarWolvesMP (`SW-MP`)

Guide for AI coding assistants working in this repository.

## 1. Project Overview
- **Goal**: Online 2-player multiplayer (CO-OP Pirate Waves & 1v1 Arena) for **Star Wolves (2004)** without modifying `StarWolves.exe` or `DATA\Data.dat`.
- **Architecture**:
  - `sw_mp.dll` (`src/`): Win32 **x86 (32-bit)** DLL injected into `StarWolves.exe`, built with C++20, MinHook v1.3.3, and ENet v1.3.18.
  - `sw_mp_launcher.exe` (`src/launcher/`, `ui/`, `lang/`, `assets/`): Pre-game Hangar & Lobby launcher with hybrid UI (**WebView2** loaded dynamically via `LoadLibraryW` on Windows; automatic **localhost HTTP + browser UI** fallback under Wine/Proton or when WebView2 is unavailable).
  - `mod_data/`: 109 custom mod files (7 faction Mothership `.IMD`/`.dds` variants, Hero Variant B portraits, `Carcasses.xml`, `Pilots.xml`) automatically synced into `<Star Wolves>\DATA\` by the launcher.

## 2. Target Binary (Strict PE Match)
`MpHooks::VerifyStarWolves1PE()` verifies these exact PE values before installing hooks:
- Executable: `StarWolves.exe` (Steam release)
- `ImageBase`: `0x00400000`
- `TimeDateStamp`: `0x430EFB16`
- `SizeOfImage`: `0x00312000`

## 3. Build, Test & Verification Commands
Run from repo root on Windows with Visual Studio C++ x86 tools & CMake installed:
```bat
scripts\build.bat
```
- Outputs: `build\sw_mp.dll`, `build\sw_mp_launcher.exe`, plus copied `ui\`, `lang\`, `assets\`, `mod_data\`, and `WebView2Loader.dll`.
- Dual-instance local test (`127.0.0.1:27015`, auto-detects `StarWolves.exe` or accepts optional path / `SW_GAME_EXE`):
  ```bat
  scripts\launch_dual_test.bat
  ```
- Browser/Wine HTTP fallback smoke test:
  ```bat
  build\sw_mp_launcher.exe --browser --no-open
  ```

## 4. Non-Negotiable Invariants
1. **No hardcoded local/user paths**: Never embed developer drive letters or user profile paths in C++, JS, CMake, or scripts. Game discovery belongs in `GameLocator` (`--game` -> `sw_mp.ini` -> launcher dir -> Steam Registry/`libraryfolders.vdf` -> drive scan -> Wine `Z:\home\...\Steam`).
2. **Never statically link `WebView2Loader.dll.lib`**: `sw_mp_launcher.exe` must have zero static import dependency on `WebView2Loader.dll` (verify with `dumpbin /imports`) so Wine/Proton and Windows systems without WebView2 can start and fall back to `LocalWebServer`.
3. **Asset routing split in `ui/`**:
   - WebView2 mode (`window.chrome && window.chrome.webview`): uses `https://swmp.assets/<rel>` and `body.webview2-mode` (because `SetVirtualHostNameToFolderMapping` on `swmp.app` intercepts relative `/assets/*` before `WebResourceRequested`).
   - Browser/HTTP mode: uses `/assets/<rel>` served by `LocalWebServer`.
4. **Keep `DllMain` Loader-Lock-Safe**: `src/dllmain.cpp` must only spawn `BootstrapThreadProc`; all logging, `MpSession::InitFromEnv()`, and `MpHooks::Install()` run outside `DllMain` so `CreateRemoteThread(LoadLibraryA)` never deadlocks under Windows or Wine.
5. **Never modify `DATA\Data.dat`**: Loose overrides go in `mod_data/` (synced to `<gameDir>\DATA\`).
6. **Decoupled from `StarWolvesDX11`**: Keep `SW-MP` strictly independent of the sibling DX12/DXR renderer project.
7. **Do not break protocol / ABI backwards compatibility silently**: Bump `kProtocolVersion` in `src/net/Protocol.h` if any packed struct changes.

## 5. Repository Map & Further Reading
- **[docs/AI_KNOWLEDGE_BASE.md](docs/AI_KNOWLEDGE_BASE.md)** — Full architecture, networking/docking/radar/hangar knowledge, solved pitfalls, and release history (`v0.1.0`..`v0.2.2`).
- **[docs/GAME_INTERNALS.md](docs/GAME_INTERNALS.md)** — How the game's data works: `Data.dat` is a ZIP (read-only extraction recipe), loose `DATA\` overrides, GUI `.scr` screens (main menu), level scripts, loc keys.
- **[docs/RE_MAP.md](docs/RE_MAP.md)** — Core Star Wolves PE offsets, vtables, `Carcass`/`Ship`, `CommandQueue`, weapon classes, and Lua bindings.
- **[DESIGN.md](DESIGN.md)** — Original Host-Authoritative + Strict Puppet Client design document.
- Key source directories:
  - `src/hooks/MpHooks.h/.cpp` — All MinHook detours, SEH helpers, radar, docking/undocking, hangar, trade station, special actions, and loot.
  - `src/net/Protocol.h`, `src/net/MpSession.h/.cpp`, `src/net/EnetTransport.h/.cpp` — ENet networking & simulation state.
  - `src/game/HangarCatalog.h/.cpp` — Budgets (up to 10M Cr), role-matched starter squads, auto-equip, skins/variants.
  - `src/launcher/` — `LauncherMain.cpp`, `ClientWindow.cpp`, `GameLocator.cpp`, `LocalWebServer.cpp`, `GameAssets.cpp`, `Localization.cpp`.
