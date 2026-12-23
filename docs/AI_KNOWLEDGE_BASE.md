# StarWolvesMP (`SW-MP`) — AI Knowledge Base & Engineering History

Consolidated technical memory from reverse-engineering, implementation, debugging, and Wine/Proton porting sessions so any developer or AI assistant can resume immediately without re-discovering past findings.

---

## 1. Core Multiplayer Architecture

### 1.1 Host-Authoritative + Strict Puppet Client (Mirrored Sides)
- **Why Mirrored Sides**:
  - Host (`Player 1`) runs Fleet 1 (`netId 1000..1999`, Mothership `1001`) as local `Player` and Fleet 2 (`netId 2000..2999`, Mothership `2001`) as non-AI controlled objects.
  - Client (`Player 2`) spawns Fleet 2 as its local `Player` and Fleet 1 as non-Player objects (`Enemy` or allied CO-OP side), suppressing local damage/ODE drift/AI auto-fire.
  - Both players keep 100% native UI controls (marquee box selection, hotkeys, tactical RMB move/attack orders, hangar docking/undocking UI).
- **NetID Allocation (`src/net/Protocol.h`)**:
  - `1000..1999`: Fleet 1 (`1001` = Player 1 Mothership)
  - `2000..2999`: Fleet 2 (`2001` = Player 2 Mothership)
  - `3000..3999`: CO-OP Pirate Wave spawns
- **ENet Protocol (`kProtocolVersion = 27`, UDP default port `27015`)**:
  - `MsgType` (1..39): `Hello`, `Chat`, `SetPause`, `SyncState`, `ShipSnapshot`, `PlayerOrder`, `SpawnArena`, `ShipDestroyed`, `WeaponShot`, `MissileLaunch`, `CoopWave`, `FleetConfig`, `HangarBudget`, `LaunchCustom`, `MatchReady`, `LootSpawn`, `LootPickupReq`, `LootCollected`, `UseSpecial`, `ShipLoadoutSync` (extended with `hullTemplate`, `pilotId`, `flags`), `FlightSync`, `RescuePod*`, `Campaign*`, `MatchLeft`, `RoundPatrolOrder`, `ShipStanceSync`, `ShipCombatHudSync`, `PilotXpSync`, `PilotPerkSync`, `StationStockDelta`, `CampaignSaveSyncAck`.
  - `MsgHello` carries `playerName`, `swMpVersion` (`kSwMpVersion` from `src/core/Version.h`), and `dx12Version` (`localDx12`).
  - `OrderType` (1..8): `Move`, `Attack`, `Stop`, `Escort`, `Dock`, `Undock`, `AttackMissile`, `ComeToPortal`.
  - `ShipSnapshot` flags include `bDocked` (bit 2) so Host maintains dock/undock truth.

### 1.3 [Removed from this branch] Peer Version Verification & One-Click Auto-Updater (`src/launcher/Updater.h/.cpp`)
> Historical. The launcher and its updater were deleted on `in-game-lobby`; see `main` history. The in-game lobby blocks Ready and Start when `MsgHello.swMpVersion` or the protocol version differs. The updater was rewritten for the starter: `src/starter/Updater.cpp`.
- **Peer Verification**:
  - `SW-MP` mismatch (or protocol mismatch) **blocks** `Ready` / `Launch Mission` and displays a red warning banner (`#update-bar`) with one-click **UPDATE SW-MP**.
  - `StarWolvesDX11` (`DX12+DXR`) mismatch is **informational** (badge + amber banner + optional **INSTALL DX12** / **UPDATE DX12**), allowing Linux/Proton players without DX12 to still co-op cleanly.
- **GitHub Releases Check & Self-Update (WinHTTP + `miniz`, MSVC & MinGW-w64 compatible)**:
  - Queries `https://api.github.com/repos/anchorit3/SW-MP/releases/latest` and `https://api.github.com/repos/anchorit3/StarWolvesDX11/releases/latest`.
  - Detects local DX12 version via `<gameDir>\d3d9.dll` + `sw_dx12_version.txt` (`"none"`, `"legacy"`, or `"vX.Y.Z"`).
  - SW-MP update renames locked running binaries to `*.old` (cleaned up on next startup via `CleanupOldUpdateFiles`), preserves `sw_mp.ini`, re-syncs `mod_data/`, and relaunches cleanly.
  - DX12 update/install extracts into `<gameDir>`, preserves existing `sw_dx11.ini`, and stamps `sw_dx12_version.txt`.

### 1.2 [Removed from this branch] Pre-Game Launcher, Hangar & Cross-Platform UI (`src/launcher/`)
> Historical. Replaced by `src/starter/` plus the in-game lobby screen (`SwMpLobby.scr`, `docs/GAME_INTERNALS.md` section 8). The fleet rules below still apply to `src/game/HangarCatalog.cpp`.
- **Hybrid UI Design**:
  - **Windows default**: Embeds Edge WebView2 (`swmp.app` virtual folder mapped to `ui/`, custom assets via `https://swmp.assets/*` intercepted by `WebResourceRequested`, IPC via `window.chrome.webview.postMessage`).
  - **Wine/Proton & Fallback Mode**: Detected via `IsRunningUnderWine()` (`GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != nullptr`), `--browser` CLI flag, or if `LoadLibraryW("WebView2Loader.dll")` / `CreateCoreWebView2EnvironmentWithOptions` fails.
  - Starts `LocalWebServer` on `127.0.0.1:0` (non-blocking `select()` with 50ms poll in `AcceptLoop`), serves static `ui/` files, `/assets/*`, `GET /api/catalog`, `GET /api/state?rev=<N>&catRev=<M>` (`204 No Content` when unchanged, 150ms poll in `ui/app.js`), and `POST /api/cmd` (marshaled to Win32 main thread via `WM_APP + 20`).
  - Shows a compact Win32 control window (`580x250`) with the bound URL, **Open in Browser**, **Copy URL**, **Browse StarWolves.exe...**, and **Quit**.
- **Automatic `StarWolves.exe` Discovery (`GameLocator.cpp`)**:
  1. CLI `--game` (file or folder)
  2. Persisted `sw_mp.ini` (`[Paths] GameExe=...`) next to `sw_mp_launcher.exe`
  3. Same / parent directory of `sw_mp_launcher.exe`
  4. Steam Registry (`HKCU\Software\Valve\Steam\SteamPath`, `HKLM\SOFTWARE\...\Valve\Steam\InstallPath`) + parsing `steamapps\libraryfolders.vdf` (converting Linux `/...` paths to `Z:\...`)
  5. Common Windows / GOG / SteamLibrary paths across drives `C:`..`Z:`
  6. Linux home folders via `Z:\home\*\` (`.local/share/Steam`, `.steam/steam`, `.steam/debian-installation`, Flatpak `.var/app/com.valvesoftware.Steam/data/Steam`) + their `libraryfolders.vdf`
  - Can also be selected manually anytime via **LOCATE EXE** / **BROWSE...** (`GetOpenFileNameW`), which saves to `sw_mp.ini`, syncs `mod_data/`, reloads `GameAssets`, and increments `catalogRev`.
- **Launcher Fleet & Shop Rules (`src/game/HangarCatalog.cpp`)**:
  - Budgets up to `10,000,000 Cr` (`kMaxBudgetCredits`), presets from `25k` to `10M`.
  - Role-matched starter squads & `AutoEquipPilotSlot` / `AutoEquipBaseLoadout` over the full catalog.

---

## 2. Verified Engine Hooks & Subsystems (`src/hooks/MpHooks.cpp`, `Hooks*.cpp`, `MpHooksInternal.h`)

Beyond the base offsets in `RE_MAP.md`, later sessions reverse-engineered and verified the following subsystems on `StarWolves.exe` (`TS=0x430EFB16`):

### 2.1 Bidirectional Hangar Docking & Undocking Sync
- `BigShipHangar::PlaceShipToHangar`: `0x00599AD0` (`__thiscall`, `(void* fighterShip, int32_t flag)`).
  - Redirects Fleet 2 fighter docking into `#2001` Mothership hangar cleanly.
- `BigShipHangar::LaunchShip`: `0x005996C0` (`__thiscall`, `(int32_t slotIdx)`).
- `BigShipHangar::FindShipSlot`: `0x00599570`, `BigShipHangar::GetShip`: `0x00599670`.
- `CommandDock::ctor`: `0x004A1370` (vtable `0x0064F488`), `CommandComeToHangar::ctor`: `0x004A16E0` (vtable `0x0064F4BC`).
- **Critical Undock Lock Fix (`ResetLaunchControllerBayLockSEH`)**:
  - Launching or remote-placing a fighter locks the hangar bay's `LaunchController` (`+0x34` stores occupying entity ID, `+0x30` stores launch timer).
  - Must reset `launchCtrl + 0x34 = *(uint32_t*)0x006D77D0` (`kAddrInvalidEntityId`) and optionally zero `+0x30`, otherwise subsequent undocks freeze permanently!
- **No Echo & No Client Post-Launch Drift**:
  - Do not echo `OrderType::Dock` back to Client when remote dock applies; suppress internal `LaunchController` post-launch exit `Move` return address `0x004C5662` on Client (`Hook_ShipPushCommand`).

### 2.2 In-Game Hangar, Trade Station ("Bastion-7"), & Stocznia Tab Fix
- `BaseWindow2::Init`: `0x00529FB0` (triggers `MpSession::OnLocalHangarClosed()` on exit so module loadouts sync via `MsgType::ShipLoadoutSync`).
- `PlayerTeam::SetCurrentTradeStation`: `0x00549630` + `UIScreenStack::PopScreen`: `0x00479000`.
- Trade station coordinates `kTradeStationPos = { -390.0f, -15.0f, -340.0f }`, `kTradeDockTriggerRadius = 95.0f`, `kTradeDockResetRadius = 135.0f` — flying near Bastion-7 opens the dock prompt enabling ship/module shop purchases in CO-OP.
- **Stocznia ("Shipyard") Tab Reset Fix**:
  - `GameStateMachine::GetCurrentState` (`0x004B5800`): spoofed when called from `BaseWindow2` (`0x00508944`, `0x005281E8`) AND **`0x00527B87` (`BaseWindow2::OnActivate`)** so closing Info / Buy / Sell popups at Bastion-7 does not forcibly switch back to the Ship tab or block Mothership module installation.

### 2.3 Shared Co-op Radar Visibility
- Hooked `ShipAttachedRadar::CollectVisible` (`0x0054F7F0`), with helpers `MapRadar::CollectVisible` (`0x0054FA80`) and `Ship::GetMaxRadarRange` (`0x005A2590`), `kVtableMapRadar0 = 0x0065D608`, `kVtableMapRadar1 = 0x0065D600`.
- Ensures Player 1 and Player 2 share fog-of-war / radar detection of pirates and loot in CO-OP mode.

### 2.4 Special Actions, Floating Loot, & LocManager
- `ComplexSpecialAction::ExecuteBase`: `0x005BC1D0`, `SimpleSpecialAction::ExecuteBase`: `0x005C09A0`, `ModuleFactory::CreateFloatingModule`: `0x0058E080`.
- `GetLocManager`: `0x00418670`, `LocMap::find`: `0x0046AD40` (used to patch in-game menu exit text to **"Wyjdź do lobby"** / **"Exit to lobby"**).
- `Ship::MountModule`: `0x005A58C0`, `Ship::UnmountModule`: `0x005A4040`, `ModuleFactory::CreateModule`: `0x0058DE90`.

---

## 3. Custom Mod Assets (`mod_data/` & `scripts/build_variant_assets.py`)

- `mod_data/` bundles **109 files (~31.1 MB)**:
  - `Game\Carcasses.xml`, `Game\Pilots.xml`
  - 14× `OBJECT\mship_{INOCO01,LLANOW1,NAVY001,PATROL1,PIRATE1,TRIADA1,USS0001}{,_e}.IMD`
  - 21× `TEXTURE\mship_{...}_{e,id1,id2}.dds` (main hull + rear engine pods `mship_*_e.IMD/.dds` with faction logos painted into verified UV decal zones on `id1` & `id2`)
  - 72× `TEXTURE\Interface\{Carcass,Pilot}\{32,64,128}\MP_*.dds` (faction Mothership icons + Heretic + Hero Variant B portraits)
- Launcher copies missing or different-sized files from `<exeDir>\mod_data\` into `<gameDir>\DATA\` at startup and after changing `StarWolves.exe`.
- Re-generation tool: `python scripts/build_variant_assets.py --game-data "<Star Wolves>\DATA" --out-data mod_data`.

---

## 4. Hard-Won Pitfalls & Solved Bugs

1. **WebView2 `SetVirtualHostNameToFolderMapping` + `/assets/*` conflict**:
   - Mapping `https://swmp.app` to `ui/` caused WebView2 to handle `/assets/*` as missing disk files (404) before `WebResourceRequested` fired.
   - **Fix**: Keep `https://swmp.assets/*` for WebView2 (`body.webview2-mode`) and `/assets/*` for Browser/HTTP mode via `ASSET_BASE` in `ui/app.js` and `styles.css`.
2. **Wine / Proton `CREATE_SUSPENDED` + `CreateRemoteThread` 10s Timeout & `STILL_ACTIVE`**:
   - Under Wine/Proton, launching `StarWolves.exe` with `CREATE_SUSPENDED` and immediately injecting via `CreateRemoteThread(LoadLibraryA)` timed out after 10s; `GetExitCodeThread` returned `STILL_ACTIVE` (`259 != 0`), causing `InjectDll` to report false success while launching unmodded `StarWolves.exe`.
   - Additionally, `DllMain` initialized MinHook/ENet inside the Loader Lock.
   - **Fix (`v0.2.2`)**: Moved `sw_mp.dll` initialization to `BootstrapThreadProc` in `src/dllmain.cpp`. On Wine (`IsRunningUnderWine()`), launch `StarWolves.exe` unsuspended, call `WaitForInputIdle(4000) + Sleep(300)` before `InjectDll`, verify `WaitForSingleObject == WAIT_OBJECT_0` and `exitCode != 0 && exitCode != STILL_ACTIVE`, and do not minimize the Browser control window.
3. **PE Import Independence for Wine**:
   - Never link `WebView2Loader.dll.lib` statically; resolve `CreateCoreWebView2EnvironmentWithOptions` via `LoadLibraryW`/`GetProcAddress`. Confirm with `dumpbin /imports`.
4. **Winsock `AcceptLoop` Shutdown**:
   - Use `select()` with a 50ms timeout before `accept()` in `LocalWebServer::AcceptLoop()` so `Stop()` joins cleanly without waiting on a blocking socket.
5. **PowerShell Test Closing on Windows 11**:
   - Windows 11 attaches `UAC_InputIndicatorOverlayWnd` to Win32 GUI processes, confusing `.NET`'s `Process.MainWindowHandle`. Automated tests must locate `"StarWolvesMPClientWndW"` by PID via `EnumWindows` when sending `WM_CLOSE`.
6. **64-bit vs 32-bit `LoadLibraryA` Testing Trap**:
   - When writing ad-hoc test injectors for `StarWolves.exe` (x86), `GetProcAddress(GetModuleHandle("kernel32.dll"), "LoadLibraryA")` must run in a **32-bit** process (`SysWOW64\WindowsPowerShell`), never 64-bit PowerShell!

---

## 5. Release History

- **v0.1.0** (`3e06f13`..`2638124`): Initial standalone MP release (`sw_mp.dll` + WebView2 launcher, Co-op & 1v1, bidirectional docking/undocking, Bastion-7 trade station & in-game hangar, shared co-op radar, 7 faction Mothership skins, Hero Variant B, up to 10M Cr budgets).
- **v0.2.0** (`ced3e77`): Removed all hardcoded paths, added `GameLocator` (Steam VDF + Wine `Z:\home\...`), `LocalWebServer` browser UI fallback for Linux/Wine/Proton, dynamic `WebView2Loader.dll` loading, and bundled `mod_data/` auto-installer.
- **v0.2.1** (`c9cec37`): Restored `https://swmp.assets/*` routing in WebView2 mode (`body.webview2-mode`) to fix missing icons/textures on Windows.
- **v0.2.2** (`6a67d28`): Fixed Wine/Proton `InjectDll` 10s deadlock (`WaitForInputIdle`, strict `STILL_ACTIVE` check) and moved `sw_mp.dll` initialization out of `DllMain` into `BootstrapThreadProc`.
- **Linux MinGW & Wine Stability** (`52fb7dd`, `6d03ccf`): Fixed null `outQuat` write in `TryReadShipTransformSEH`, added tick suffix to handoff filenames to prevent Wine PID collisions, and added MinGW-w64 cross-compile (`scripts/build_linux.sh`, `src/mingw-compat/`) + Proton helper (`scripts/run_linux.sh`).
- **v0.3.0** (`6548fba`): Added Protocol v15 peer version verification (blocking on `SW-MP` mismatch, informational + optional install/update on `StarWolvesDX11` DX12+DXR), WinHTTP GitHub Releases check, and one-click `miniz` self-updater/DX12 installer.
- **v0.3.1** (`0c3faf7`): Batched `MH_EnableHook(MH_ALL_HOOKS)` in `MpHooks::Install()` (eliminating 19 separate `SuspendThread` cycles under Wine/Proton), logged `kSwMpVersion` in `sw_mp.dll`'s startup banner, split 6-fighter squads across two flights (`flt` + `fltB`, max 3 per flight to prevent `WhereIsMyPosition` formation log spam), and tuned Wine post-launch wait to `WaitForInputIdle(1500) + Sleep(150)`.
- **v0.3.2**: Bumped to Protocol v16; hardened `Hook_ShipPushCommand` via verified `StarWolves.exe` return-address whitelists (`0x00546387..0x00546E22` UI, `0x00547247` formation move, `0x004C5662` launch exit, `0x0059AE49` hangar notify, `0x004DF8FE` AI auto-dock) to shield Fleet 2 from Host `aGrp` AI while unblocking Fleet 2 wingmen, plus `OrderType::AttackMissile` (`0x64F398`, `0x004A06A0`/`0x004A0710`). Added `sw_mp.ini` `[Profile]`/`[Fleet]` local persistence across launcher restarts, `mp_arena` splash/precache files (`DATA\GUI\Splash\mp_arena.{spl,dds}`, `DATA\PreCache\mp_arena.txtcache`), and `Hook_ResolveVoicePath @ 0x0057B040` remapping `MP_*_B` radio voiceovers to base hero folders.
- **v0.3.3**: Added host-authoritative CO-OP hangar budget clamping (`kMaxBudgetCredits`) with revision tracking (`g_hangarRevision`) and `SendHangarBudget` synchronization across peers, fixed `NOMINMAX` macro redefinition warnings on MSVC builds, and updated `.gitignore` rules.
- **v0.3.4**: Fixed native bidirectional flight synchronization (`Flight::AddPilot @ 0x00553370`, `Flight::SetLeaderPilot @ 0x00553250`, `Ship::GetFlight @ 0x005A1FF0`, `Flight::RemovePilot @ 0x00552DA0`, `Flight::AutoPickLeader @ 0x00553540`, `Group::CreateFlight @ 0x005559C0`), preserved wingman `TaskWingman` formation orders (`MpHooks::IsFlightLeader`), enabled full multi-ship wing docking with blue docking arrows (`kRetWingmanSplitDock = 0x004DF8FE`), fixed Client bottom portrait HUD refresh on dock (`SelectionManager::DeselectShip @ 0x004F18C0` + Flight Event `5` emission in `ForceDockShipNative`), and synchronized right-side ally/enemy HUD badges and 3D tactical map visibility across dock/undock/split/merge (`Flight::IsVisible @ 0x00550380`, `ContactFlightBadge::Update @ 0x00520B80`, `ContactFlightBadge::RebuildShips @ 0x00520CE0`, `ContactsPanel::AddFlightBadge @ 0x00520FD0`, `ContactsPanel::Tick @ 0x00521530`).
- **v0.3.5**: Added native Polish (CP1250) and English `mp_arena.loc` localization files (`#M_mp_arena_name`, `#M_mp_arena_sector`, `#M_mp_arena_system`, `#M_mp_arena_short_desc`, `#M_mp_arena_desc`) eliminating `"Not found string"` text on the loading screen, replaced `mod_data/TEXTURE/Interface/Splash/mp_arena.dds` with a `LoadingWindow2`-compatible 2-panel mission splash (`level_3_01.dds`) so loading screen labels and progress bar no longer overlap the frame border, and added byte-level content comparison (`FilesHaveIdenticalContent`) to `InstallModDataToGameDir` in `src/launcher/GameLocator.cpp` so same-size asset replacements overwrite stale copies on update.