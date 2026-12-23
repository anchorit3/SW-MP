# Star Wolves – Game Internals (data side)

How the game's data and UI are organised, learned by reading `Data.dat` **read-only**. Binary-side facts (addresses, vtables) are in `RE_MAP.md`; mod architecture is in `AI_KNOWLEDGE_BASE.md`.

> Rule: never modify `DATA\Data.dat` (AGENTS.md invariant 5). Reading it is fine. Always extract into a scratch directory, never into the game folder.

## 1. Archive and loose-file layout
- `<game>\DATA\Data.dat` (~867 MB) is a **plain ZIP** (stored/deflated, `PK` header). Every entry is prefixed with `Data/`.
- `<game>\DATA\` also holds loose folders that **override** the archive. The engine VFS (`VFS::FileExists` `0x005C8570`) checks the loose tree, and the `Data/` prefix is dropped: `Data/Game/Carcasses.xml` in the archive is overridden by `DATA\Game\Carcasses.xml`.
- Evidence: this repo already ships `mod_data/{Game,OBJECT,TEXTURE}` (copied into `DATA\`) and the loose `DATA\Scripts\mp_arena\` level, and they take effect.
- **Consequence:** any file in the archive can be replaced or extended by a loose copy, with no archive edit. **Verified for `GUI/*.scr`** (2025-12-11 test: a loose `DATA\GUI\MainMenu2.scr` replaced the "Credits" caption in the live menu).

### Extraction recipe (read-only)
```sh
SCR=<scratch dir>            # NOT the game folder
D="<game>/DATA/Data.dat"
sha256sum "$D" > $SCR/before.sha
mkdir -p $SCR/datdat && cd $SCR/datdat
unzip -l "$D" | less                          # list
unzip -q "$D" 'Data/GUI/*' 'Data/Game/*' 'Data/Scripts/*' 'Data/XMLSchema/*' 'Data/AI/*'
sha256sum -c $SCR/before.sha                  # archive must be unchanged
```
Skip `TEXTURE`, `OBJECT`, `SOUND`, `Music` unless needed (most of the size). Archive top-level groups: `AI`, `Environment`, `Game`, `GUI`, `LocData/<lang>`, `Music`, `OBJECT`, `PFX`, `PreCache`, `Scripts`, `SOUND`, `TEXTURE`, `VideoDescription`, `XMLSchema`.

## 2. Content map
| Path (in archive) | What it is |
|---|---|
| `GUI/*.scr` | One GUI screen per file, INI-like: `MainMenu2.scr`, `InGameMenu.scr`, `BaseWindow2.scr` (hangar/base), `Options.scr`, `Loading.scr`, `WindowSave/Load.scr`, … |
| `GUI/*.def` | Shared definitions: texture/9-slice sets (`game_menus.def`, `textures_main.def`), panels, system styles |
| `GUI/strings.dat`, `StandartColors.xml` | String/colour tables (`IntStd`, `White`, `Gray`, …) |
| `Scripts/<Level>/` | Lua level scripts: `level.lst` (include list) + `coordinates/declare/objects/movie/player/triggers.script`. `Scripts/Menu` is the 3D main-menu background level |
| `Game/*.xml` | Data tables: `Carcasses` (ships/stations), `Modules`, `Pilots`, `Rockets`, `Specials`, `Perks`, `Missions*`, … Schemas in `XMLSchema/*.xsd` |
| `LocData/<lang>/*.loc`, `*.txt`, `Levels/…` | Localisation (`m_*.loc`), credits/help, per-level text and voice |
| `Environment/MainMenu.env` | Environment of the main menu scene |
| `AI/AI.ini` | AI tuning |

## 3. GUI screen format (`*.scr`)
INI sections, one per widget. Key points seen in `MainMenu2.scr`:
- `[MainMenu2]` is the window (`class=GUIWindow`, `child=N`, `objectK=<section>`, `hot_keyK` / `hot_keyK_action`). Child widgets are other sections, referenced by name. Classes seen: `GUIWindow`, `GUIPanel`, `GUIText`, `GUIMenu`.
- `GUIMenu` is a vertical item list: `item_count=N` (a `;` after a value separates alternatives, e.g. `item_count=6;7`, `top=150;145`; the `;x` part is presumably a variant, unconfirmed), then `itemK_caption`, `itemK_hint`, `itemK_enabled`, optional `itemK_action` (only `A_QUIT` exists on this screen).
- Main menu items (`pMenuMM`), index → caption key: 0 `#UI_ResumeGame`, 1 `#UI_StartNewGame`, 2 `#UI_Tutorial`, 3 `#UI_LoadGame`, 4 `#UI_Credits`, 5 `#UI_Quit` (`A_QUIT`). Right menu (`pMenuSetting`): `#UI_UserProfileSelect`, `#UI_Options`, `#UI_GameControls`.
- Captions beginning with `#` are loc keys resolved through the engine `LocMap` (`GetLocManager` `0x00418670`, `LocMap::find` `0x0046AD40`; the mod patches entries at runtime via `PatchLocMapEntry`). Captions without `#` render as literal text (verified).
- Item **clicks other than `A_QUIT` have no action in the file**, so they are dispatched by index in engine code. Finding that dispatcher in `StarWolves.exe` is the next RE step.

## 4. Game flow (from RE_MAP)
`GameStateMachine` (`WorldManager + 0x11C`, `SetState` `0x004B5C00`): `0x0A` LoadLevel, `0x0B` MainMenu2, `0x0C` IntroVideos. Levels start via `WorldManager::StartLevel` (`0x00490090`) then `SetState(LoadLevel)`. Level folders under `Scripts/` need `level.lst`.

## 5. Open questions
1. ~~Does a loose `DATA\GUI\MainMenu2.scr` override the archive copy?~~ **Yes, verified.** Literal captions (no `#`) also render.
2. ~~Where are clicks on `pMenuMM` items handled?~~ **Answered in Section 6 / RE_MAP.**
3. Is `item_count=6;7` a runtime variant (e.g. 7 when a save exists)? Adding a 7th item may need the dispatcher to know it.
4. Which loc file holds `#UI_*` keys (not found in the extracted GUI/LocData text; likely a `.loc` file or in the exe).

## 6. How the main menu is wired (verified)
- `GameMainMenu2::Show` (`0x004FE900`) loads `MainMenu2.scr`, then attaches click handlers **by item index** (0–4 in `pMenuMM`; 0–2 in `pMenuSetting`). Items without a handler fall back to the `.scr` `itemK_action` (only `A_QUIT` exists). Details and addresses: `RE_MAP.md` → "Main menu".
- Therefore an extra menu entry needs two parts: a loose `DATA\GUI\MainMenu2.scr` that adds the item (data), and a hook in `sw_mp.dll` that sets that item's click handler after `Show` (code).
- Disassembly tooling on NixOS: `nix-shell -p radare2 --run "r2 -q -e bin.relocs.apply=true -e scr.color=0 -c 'aaa; axt <addr>; pdf @ <addr>' StarWolves.exe"`. Find code by string xrefs (`izz~Name`, then `axt`). `af` may mis-detect function starts; confirm with the `push ebp/fs:[0]` SEH prologue.

## 7. Widgets available for a custom screen
Classes used across `GUI/*.scr`: `GUIPanel`, `GUIButton`, `GUIText`, `GUIWindow`, `GUIAdvText`, `GUICheckBox`, `GUIProgressBar`, `GUIMenu`, `GUIScrollPanel`, `GUIRadioButton`, `GUIPopupMenu`, `GUIEdit` (text input with `MaxLength`, `InputMask`, `InvertMask`; see `UserProfileWindow.scr` `[pEdit]`), `GUIScreenLog`, `GUIConsole`. This covers a lobby: name/IP edits, host/join/ready buttons, a scroll panel for the player list. Screens are native C++ classes created by id; see `RE_MAP.md` → "UI screens". A new `.scr` alone is not enough, a screen class must load it.

## 8. Custom screen recipe (what `SwMp*.scr` + `src/hooks/LobbyScreen.cpp` do)
1. Ship `DATA\GUI\<Name>.scr` (loose, via `mod_data/GUI/`) with a `[<Name>]` `GUIWindow` section.
2. Hook the screen factory (`0x4787B0`) for a spare id, build a Credits-sized object and give it a copy of the base screen vtable whose slot 34 loads the `.scr` (see `RE_MAP.md` "UI screens").
3. After the load, bind widgets by name, set text with EngString, attach click handlers to `GUIMenu` items (`item+0x7C`), and for several `GUIEdit`s emulate focus (see `RE_MAP.md` "GUI widgets").
4. Open it from a menu item handler with `UIScreenStack::PushScreen(gameInterface+0x8C, id, 0)`.

What a screen in the look of the between-mission screens needs (see `GuiKit.cpp`):
- The main menu registers only `system.def` and the `DATA\TEXTURE\GUI\*.ini` textures. Everything else is drawn white until `ReadTextureFile` (`0x46F860`, `ecx = *(guiManager+0x2C)`) has read `common.def`, `panels.def`, `LevelUp2.def` and `Dynamic\{Inventory,Hangars,Pilots}.def`, before the window is loaded.
- Widget vtable: `0x40` set texture by pointer, `0x44` set texture by registered name (`EngString&, 0`), `0x38`/`0x3C` set width/height; left/top are plain ints at `+0x128`/`+0x12C`.
- Image files: `0x46F130` (texture manager, dds, tuv, `int[2]` zeros, 0, index, out). Pilot portraits by pilot XML name: `0x4E9DC0` with the manager from `0x48F560`.
- Later siblings are drawn on top and take the click, even if hover reaches the widget below. Tabs must come after the panels they overlap.
- `|` is a line break in `GUIText`. A section can be a child of several parents; find such copies with `FindWidget(parent, name)`.
Test with `scripts/run_linux.sh` (the starter injects the DLL and boots to the main menu; starting the game from Steam does not load the mod).
