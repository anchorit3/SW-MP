# AGENTS.md — StarWolvesMP (`SW-MP`)

Guide for AI coding assistants working in this repository.

## 1. Project Overview
- **Goal**: Online 2-player multiplayer (CO-OP Pirate Waves & 1v1 Arena) for **Star Wolves (2004)** without modifying `StarWolves.exe` or `DATA\Data.dat`.
- **Architecture**:
  - `sw_mp.dll` (`src/`): Win32 **x86 (32-bit)** DLL injected into `StarWolves.exe`, built with C++20, MinHook v1.3.3, and ENet v1.3.18. It adds a **Multiplayer** item to the game's main menu and shows the lobby as a native game screen.
  - `sw_mp_starter.exe` (`src/starter/`): copied into the game folder. Syncs `mod_data/` into `DATA\`, starts `StarWolves.exe` and injects `sw_mp.dll`. Has no UI beyond error message boxes.
  - `mod_data/`: loose `DATA\` overrides. `GUI/MainMenu2.scr`, `GUI/SwMpLobby.scr` and `GUI/SwMpFleet.scr` define the menu entry, lobby and fleet editor screens; the rest are faction Mothership `.IMD`/`.dds` variants, Hero Variant B portraits, `Carcasses.xml`, `Pilots.xml`.
  - The former WebView2/browser launcher was removed on branch `in-game-lobby`; it remains in git history on `main`.

## 2. Target Binary (Strict PE Match)
`MpHooks::VerifyStarWolves1PE()` verifies these exact PE values before installing hooks:
- Executable: `StarWolves.exe` (Steam release)
- `ImageBase`: `0x00400000`
- `TimeDateStamp`: `0x430EFB16`
- `SizeOfImage`: `0x00312000`

## 3. Build, Test & Verification Commands
Windows (Visual Studio C++ x86 tools & CMake):
```bat
scripts\build.bat
scripts\deploy.bat "C:\path\to\Star Wolves"
```
Outputs `build\sw_mp.dll` and `build\sw_mp_starter.exe`. For a local two-instance test run `sw_mp_starter.exe` twice from the game folder, then Host in one and Join `127.0.0.1:27015` in the other.

Linux / NixOS (Proton): `scripts/build_dll_linux.sh --deploy` (clang-cl + xwin), `scripts/build_linux.sh` (starter, MinGW), `scripts/run_linux.sh`. Details in `CLAUDE.md`.

## 4. Non-Negotiable Invariants
1. **No hardcoded local/user paths**: Never embed developer drive letters or user profile paths in C++, CMake, or scripts. The starter uses its own directory as the game directory.
2. **Keep `DllMain` Loader-Lock-Safe**: `src/dllmain.cpp` must only spawn `BootstrapThreadProc`; all logging, `MpSession::InitFromEnv()`, and `MpHooks::Install()` run outside `DllMain` so `CreateRemoteThread(LoadLibraryA)` never deadlocks under Windows or Wine.
3. **Never modify `DATA\Data.dat`**: Loose overrides go in `mod_data/` (synced to `<gameDir>\DATA\`). Reading `Data.dat` (a ZIP) is fine.
4. **Decoupled from `StarWolvesDX11`**: Keep `SW-MP` strictly independent of the sibling DX12/DXR renderer project.
5. **Do not break protocol / ABI backwards compatibility silently**: Bump `kProtocolVersion` in `src/net/Protocol.h` if any packed struct changes.
6. **No code comments**: Names and structure carry the meaning.

## 5. Repository Map & Further Reading
- **[docs/AI_KNOWLEDGE_BASE.md](docs/AI_KNOWLEDGE_BASE.md)** — Architecture, networking/docking/radar/hangar knowledge, solved pitfalls, and release history. Sections about the old launcher are historical.
- **[docs/GAME_INTERNALS.md](docs/GAME_INTERNALS.md)** — How the game's data works: `Data.dat` is a ZIP (read-only extraction recipe), loose `DATA\` overrides, GUI `.scr` screens, custom screen recipe, level scripts, loc keys.
- **[docs/RE_MAP.md](docs/RE_MAP.md)** — Core Star Wolves PE offsets, vtables, main menu, UI screens, GUI widgets, `Carcass`/`Ship`, `CommandQueue`, weapon classes, and Lua bindings.
- **[DESIGN.md](DESIGN.md)** — Original Host-Authoritative + Strict Puppet Client design document.
- Key source directories:
  - `src/hooks/LobbyScreen`, `FleetScreen`, `LobbyModel`, `LobbyText`, `GuiKit` — Main menu entry, native lobby and fleet editor, saved profile, Polish/English texts, engine GUI access.
  - `src/hooks/MpHooks.h/.cpp` — MinHook detours, SEH helpers, radar, docking/undocking, hangar, trade station, special actions, and loot.
  - `src/net/Protocol.h`, `src/net/MpSession.h/.cpp`, `src/net/EnetTransport.h/.cpp` — ENet networking & simulation state.
  - `src/game/HangarCatalog.h/.cpp` — Budgets (up to 10M Cr), role-matched starter squads, auto-equip, skins/variants.
  - `src/starter/` — Starter executable.
