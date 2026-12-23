# CLAUDE.md

Guidance for Claude Code in this repository.

`AGENTS.md` holds the non-negotiable invariants. Read it first. `docs/GAME_INTERNALS.md` (data side, custom screen recipe), `docs/RE_MAP.md` (offsets, vtables, UI) and `docs/AI_KNOWLEDGE_BASE.md` (architecture, pitfalls) are the deep references. Do not duplicate them here.

Write no comments in code. Names and structure must carry the meaning.

## What this is

Star Wolves (2004) 2-player multiplayer mod: `sw_mp.dll` (x86, injected into the unmodified `StarWolves.exe`, MinHook + ENet) and `sw_mp_starter.exe` (syncs `mod_data/`, starts the game, injects the DLL). The lobby is a native in-game screen opened from a **Multiplayer** item in the main menu. `tests/` covers pure logic; everything on screen is verified by running the game.

## Build and run (NixOS + Proton)

- `scripts/build_dll_linux.sh [--deploy]`: `sw_mp.dll` with clang-cl + xwin (SDK 10.0.22621 in `~/.cache/xwin`, toolchain `scripts/toolchain-clang-cl.cmake`). MinGW clang cannot compile the MSVC `__try/__except` code.
- `scripts/build_linux.sh`: `sw_mp_starter.exe` with MinGW GCC, deploys it and `mod_data/` to the game folder.
- `scripts/run_linux.sh`: runs the starter in the game's Proton prefix (App ID 46270). Two windows for testing the lobby by hand: `scripts/run_two_lobby.sh` (`--build`, `--stop`), on separate copies of the game. Starting the game from Steam does not load the mod.
- Windows: `scripts\build.bat`, `scripts\deploy.bat`.
- `sw_dx11.ini` needs `Backend=DX11` and `BorderlessWindowed=0`, otherwise the game freezes on focus. The renderer is the sibling repo `../StarWolvesDX11`, read-only unless asked.
- `run_linux.sh` puts 32-bit libpulse/alsa/udev on `LD_LIBRARY_PATH`; without them the game crashes on a null sound object.

## Architecture

- Host-authoritative with mirrored sides. Host runs Fleet 1 (netId 1000-1999), client Fleet 2 (2000-2999), pirate waves 3000-3999. See `src/net/Protocol.h`.
- `src/hooks/MpHooks.cpp` (with `MpHooksInternal.h`, `HooksEntity.cpp`, `HooksFlight.cpp`, `HooksCombat.cpp`, `HooksDock.cpp`, `HooksUI.cpp`, `HooksArena.cpp`): gameplay detours at hard-coded addresses (guarded by `VerifyStarWolves1PE`) and the menu-launch spawn gate (`MenuLaunchSpawnGate`).
- `src/hooks/LobbyScreen.cpp` (id `0x1C`): hooks and the native screen. `LobbyPages` holds the frame, Lobby and Messages pages, `HangarPages` the Team and Mothership pages, `LobbyTiles` the shared tiles, tabs and ship sheet, `DragTracker` the mouse drag state. `mod_data/GUI/SwMpLobby.scr` is generated: edit `scripts/tools/make_lobby_scr.pl` and redirect its output there. `GuiKit` is the only place that touches engine GUI memory, `LobbyModel` owns the profile, `src/game/FleetEditor` holds the testable fleet logic. Purchases go to a shared local stock (`Holdings.stock`, saved in `sw_mp.ini`) and are mounted from there; selling returns half the price and the other half stays spent (`Holdings.saleLosses`); the stock counts against the budget but is never sent to the partner or into the match.
- Leaving a match sends `MatchLeft`; both games then return to the lobby and stay connected.
- `scripts/tools/sw_probe.c`: injected test driver that fakes mouse and keyboard, for unattended runs.
- `src/net/`: `MpSession` (state, `RequestHost/Connect/SetReady/LaunchCustomMatch`), ENet transport.
- `src/starter/`: starter executable. `Updater` checks the latest GitHub release before the game starts, `Package` installs it all or nothing, then the starter restarts itself with `--updated`. `SW_MP_NO_UPDATE=1` turns it off (`run_two_lobby.sh` sets it). Release tags must match `kSwMpVersion`, or every start downloads again. `mod_data/GUI/` holds the loose `.scr` files.
- Game-side rules learned the hard way (GUIEdit focus emulation, `A_RETURN` at `0x4F1060`, screen factory) are in `docs/RE_MAP.md`.
