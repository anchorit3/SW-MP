# StarWolves.exe Reverse Engineering Map (StarWolvesMP)

Verified static binary analysis of **Star Wolves (2004)** — `StarWolves.exe` (`3,190,784` bytes).

---

## PE Identity & Sections

| Field | Value |
| --- | --- |
| `TimeDateStamp` | `0x430EFB16` |
| `ImageBase` | `0x00400000` |
| `SizeOfImage` | `0x00312000` |
| `.text` | `0x00401000` .. `0x0064328C` (unencrypted, no DRM) |
| `.rdata` | `0x00644000` .. `0x006B9062` |
| `.data` | `0x006BA000` .. `0x006DBE00` |

---

## Multi-Instance & OS Imports

- `KERNEL32.dll!CreateMutexA` IAT: `0x006440CC`
  - Single call site: `0x005EA388` calls `CreateMutexA(NULL, FALSE, NULL)` (unnamed mutex — **does not block multiple instances**).
- `FindWindowA` / `OpenMutexA`: **not imported** in `StarWolves.exe`.
- Result: Multiple windowed `StarWolves.exe` processes can launch side-by-side out of the box without binary patching.

---

## Core Globals & Managers

| Symbol / Role | Address / Offset | Notes |
| --- | --- | --- |
| `g_Root` | `*(void**)0x006DA200` | Root engine singleton pointer |
| `WorldManager*` | `g_Root + 0x00` | Primary world/simulation manager (`[g_Root]`) |
| `SceneEntityMgr*` | `g_Root + 0x18` | `+0x24` = entity linked list head (`node+0x00 = itemPtr`, `node+0x08 = next`, `Carcass* = (uint8_t*)itemPtr - 8`) |
| `Timer*` | `g_Root + 0x44` | `Timer::Update` @ `0x004AC460`; 30 Hz fixed-step gate `[timer+0x38]` checked at `0x00490336` |
| `FlightManager*` | `g_Root + 0x4C` | `FindFlightById` @ `0x00556530` |
| `Engine3D*` | `g_Root + 0x78` | 3D renderer subsystem |
| `ObjectRegistry*` | `WorldManager + 0xFC` | Global ID-to-object lookup (`*(void**)((uint8_t*)worldMgr + 0xFC)`) |
| `ObjectRegistry::FindById` | `0x004E28A0` | `__thiscall`, arg `uint32_t* pId` -> returns proxy entry (`+0x20` = flag, vtable `+0x04` -> `+0x04` - 4 = `Carcass*`) |
| `g_LuaState` | `*(lua_State**)0x006D9AD4` | Main Lua state pointer |
| `RegisterGlobalLuaFunc` | `0x0055FB60` | Calls `lua_pushstring` (`0x005D30F0` region), `lua_pushcclosure`, `lua_settable` (`0x005D3400` region); Lua C wrappers in `0x0055FAA0..0x00560280` |
| `g_GodMode` | `*(uint32_t*)0x006D9DC8` | Checked at start of `Ship::ApplyDamage` (`0x005A322D`) |

---

## Active Pause & Time Scale

- **`WorldManager::SetPause(int mode)`**: `0x0048FC00` (`__thiscall`, `this = WorldManager*`)
  - Early-outs if `mode == *(int*)(this + 0x04)`.
  - Dispatches `mode` in `0..3` via jump table at `0x0048FCDC` (`+0x18` pause flag, SoundManager/Engine calls).
  - Centralized single entry point with **26 callers** across keyboard shortcuts, HUD buttons, and Lua `Pause` (`0x00566F30`):
    - `0x0048FD05`, `0x0048FD89`, `0x0048fdfb`, `0x0049053f`, `0x004b42c9`, `0x004b5605`, `0x004b7faa`, `0x004ba678`, `0x004bb2d8`, `0x004d22a2`, `0x004e36e9`, `0x004e36fd`, `0x0051db51`, `0x0051dba1`, `0x0051dbf1`, `0x0051dc41`, `0x0052f1ab`, `0x0052fef2`, `0x005333ce`, `0x00534e8d`, `0x00534ec6`, `0x00566f8a`, `0x00566fd1`, `0x005a39cf`, `0x005a3aca`, `0x005a8453`.
- **Pause/Speed HUD hint callback**: `0x0051E4B0` (jump table at `0x0051E520`) resolves live strings from `LocManager`:
  - `#UI_HintGamePaused` (`0x0065A110`)
  - `#UI_HintGame2X` (`0x0065A100`)
  - `#UI_HintGame4X` (`0x0065A0F0`)

---

## `Carcass` / `Ship` Struct Layout & Vtable

### Verified Offsets (`Carcass* this`)

| Offset | Type | Field | Verified From |
| --- | --- | --- | --- |
| `+0x20` | `uint32_t` | `bDead` (`0` = alive) | `Lua_GetPosition_Carcass` (`0x0056B982`), `GetCarcassCountInSphere` (`0x0048DF15`) |
| `+0x94` | `uint32_t` | `entityId` (unique ID) | `ObjectRegistry::FindById` (`0x004E28D5`), `Lua_GetPosition_Carcass` |
| `+0xD0` | `float` | `curHP` | `Lua_SetHP` (`0x0056C3B0`), `Carcass::ApplyDamage` (`0x00592FEA`), `Ship::ApplyDamage` (`0x005A31C7`) |
| `+0x3D8` | `float` | `maxHP` | `Carcass::ApplyDamage` (`0x00593001`), `Ship::ApplyDamage` (`0x005A31CF`) |
| `+0x4C0` | `CommandQueue` | Embedded command queue (`carcass = (uint8_t*)cmdQ - 0x4C0`) | 253 xrefs across `.text`, `Lua_Move`, `Lua_Attack` |
| `+0x4CC` | `float` | Physics / timer accumulator (`3.0f` reset on damage) | `Ship::ApplyDamage` (`0x005A321F`) |
| `+0x53C` | `PhysicsBody*` | Underlying ODE/physics body (`GetPosition` @ `0x00592530` -> `0x00403FD0`) | `Carcass::GetPosition`, `Carcass::GetOrientation` (`0x00592F80`) |
| `+0xB44` / `+0xB7C` | Prop objects | `max_energy` / `energy_restore` (in `Ship` subclass) | `0x005A51D5` |

### Verified `Carcass` Virtual Methods (`vtable`)

| Vtable Offset | Slot | Method | Representative Concrete Targets |
| --- | --- | --- | --- |
| `+0x44` | 17 | `SetPosition(const Vec3& pos, int flag)` | `0x00594150`, `0x00592200`, `0x005A5690`, `0x005A8030` (`Lua_SetPosition` `0x0056BC0B`) |
| `+0x48` | 18 | `SetOrientation(const Quat& q, int flag)` | `0x005941B0`, `0x005A0AD0`, `0x00593A00` (`Lua_SetOrientation` `0x0056A3DB`) |
| `+0x6C` | 27 | `Die()` | `0x00597000`, `0x00598210`, `0x005A8310` (`Carcass::ApplyDamage` `0x0059316D`) |

Representative `Carcass` / `Ship` vtables in `.rdata`: `0x006648C8`, `0x00664D84`, `0x00664ED0`, `0x006650AC`, `0x006652AC`, `0x00665818`, `0x00665930`, `0x00665D00`.

---

## Command Queue (`+0x4C0`) & Orders

- **`CommandQueue::PushCommand(const Command* cmd)`** = `cmdQueue->vtable[4]` (**vtable `+0x10`**)
  - Ship / Fighter / BigShip / MotherShip implementation: **`0x005A4AA0`** (`this = (void*)((uint8_t*)ship + 0x4C0)`)
  - Base `Carcass` implementation: **`0x00592850`**
  - Module fallback: `0x00474230`
- Verified `Command` constructors:
  - **`CommandAttack`**: ctor `0x0049FD80` (`this`, `Carcass* target`), vtable `0x0064F2EC`, RTTI/tag `0x0064F2E4`, `+0x08` = `Carcass* target` (increments target refcount at `target + 0x24`).
  - **`CommandMove`**: ctor `0x004A3270` (`this`, `const Vec3* dest`, `uint32_t flags`), vtable `0x0064F6FC`, RTTI/tag `0x0064F6F4`, `+0x08..+0x10` = `Vec3 dest`, `+0x14` = `flags`.

---

## Combat, Damage & 4 Weapon Classes (`Strict Puppet Client`)

### Central Damage Pipeline
- **`Ship::ApplyDamage`**: **`0x005A31B0`** (hosts `UpgradeDamageToCriticalHit` @ `0x005A32DB` and `ReduceDamageIfPilotIsHardToKill` @ `0x005A3518`; checks global god-mode flag `0x006D9DC8`).
- **`Carcass::ApplyDamage`**: **`0x00592FE0`** (clamps/subtracts `+0xD0 curHP` and triggers `vtable + 0x6C Die()` at `0x0059316D` when HP reaches `0`).

### Weapon Module Classes
| Weapon Class | Secondary `+0x4C0` Vtable | `CalcPredictedPointToShoot` | Notes / Fire & Launch Anchors |
| --- | --- | --- | --- |
| `WeaponBase` | `0x00667BFC` | — | Shared slots `+0x50`=`0x005AFF60`, `+0x6C`=`0x005AFE A0`, `+0x70`=`0x005AFFD0`, `+0x74`=`0x005B00D0` |
| `SimpleBigGun` | `0x00667D58` | `0x005B0B41` (str ref `0x005B0CB1`) | Slots `+0x6C`=`0x005B0CD0`, `+0x70`=`0x005B0E20`, `+0x78`=`0x005B0EF0`, `+0x7C`=`0x005B0D70` |
| `SmallGun` | `0x00667EC4` | `0x005B117E` (str ref `0x005B1301`) | Slots `+0x50`=`0x005B3340`, `+0x6C`=`0x005B1320`, `+0x70`=`0x005B14A0`, `+0x74`=`0x005B1E90`, `+0x78`=`0x005B1670`, `+0x7C`=`0x005B3190` |
| `TurretModule` | — | `0x005B20BF` (str ref `0x005B2241`) | Adjacent in `0x005B2000..0x005B4500` |
| `RocketModule` | `0x006685FC` | `0x005B5041` (str ref `0x005B51B1`) | **`RocketModule::Fire`** `0x005B4ECF` -> **`MissileLaunch`** `0x005B7C50` (contains `ModifyMissileDamageOnLaunch` @ `0x005B7E14`; secondary caller @ `0x005B7674`) |

### Shield & Energy Anchors
- `ShieldModule`: `shield_energy` / `shield_restore` initialized at `0x005ADD63`.
- UI Shield bar binding (`barShields` / `barShieldsBase`): `0x00525DEA..0x00525E50` (good anchor to read exact runtime `curShield` / `maxShield` offsets).

---

## Selected Lua C++ Bindings (`0x00564000..0x00576000`)

Out of **340** extracted global/method bindings:

| Lua Name | C++ Handler | Role |
| --- | --- | --- |
| `CreateTeam` | `0x00566840` | Spawn AI/Skirmish faction team |
| `CreatePlayerTeam` | `0x0056FC30` | Spawn Player team |
| `SetInitTeamRelation` / `SetGroupRelation` | `0x0056CDB0` / `0x0056D0D0` | Hostility / team alliances |
| `CreateGroup` / `CreateFlight` / `CreateCarcass` | `0x005684F0` / `0x005686D0` / `0x0056DF70` | Fleet & hull spawning |
| `AddShip` | `0x00568BB0` / `0x00573DD0` | Assign ships to flight/group |
| `GetSide` / `SetSide` | `0x00567790` / `0x005630F0` | Faction ownership |
| `GetPosition` / `SetPosition` | `0x0056B8C0` / `0x0056BAB0` | Carcass position |
| `GetOrientation` / `SetOrientation` | `0x00572980` / `0x0056A270` | Carcass quaternion |
| `SetHP` / `Kill` | `0x0056C2E0` / `0x00567E10` | Hull HP & destruction |
| `Pause` / `SetTime` | `0x00566F30` / `0x00562D40` | Pause toggle & clock |
| `Move` / `Attack` / `Escort` / `Stop` | `0x0056AA70` / `0x0056B110` / `0x00569880` / `0x00569CB0` | Skirmish / AI orders |

---

## Phase 3 Verified Combat, Shield, Escort & Projectile Addresses

- **Shield**:
  - `Ship + 0xBE4`: `float curShield` (read/clamped in HUD bar update `0x005254AF..0x0052553F` and `Ship::ApplyDamage` `0x005A35B2`)
  - `Ship::GetMaxShield()` (`__thiscall`, returns x87 `float`): **`0x005A1CE0`**
- **`CommandEscort`**:
  - Vtable: `0x0064F58C`, RTTI tag: `0x0064F584`
  - Ctor: `0x005466D0` (`this`, `Carcass* target`), Dtor: `0x004A2090`, `+0x08 = Carcass* target` (`target + 0x24` refcount)
- **`CommandStop`**:
  - Vtable: `0x0064F7A4`, Ctor: `0x004A3E90` (`this`, `uint32_t stopFlag`), Dtor: `0x004A3EF0`
- **`CommandComeToHangar`**:
  - Vtable: `0x0064F488`, Ctor: `0x004A1370` (`this`, `Carcass* targetBigShip`), Dtor: `0x004A13E0`
- **`CommandComeToPortal`**:
  - Vtable: `0x0064F4BC` (sub-vtable `0x0064F4B4`, ClassDesc `0x006D88D0`, RTTI string `0x0064F4D4` registered at `0x0063BBE8`)
  - Ctor: `0x004A16E0` (`this`, `Carcass* target`, increments refcount at `target + 0x24`), Dtor: `0x004A1750`
  - UI caller: `0x00546D80` (`PushCommand` return address `0x00546E22`)
- **`Portal`**:
  - Vtable: `0x006659A8` (`Portal::ctor` @ `0x005A0730`, ClassDesc `0x006D9DC4`, string `0x00665A3C`)
  - Position readable via `Carcass::GetPosition` (`0x00592530`) when `[portal + 0x53C]` is non-null
- **`CommandRoundPatrol`**:
  - Vtable: `0x0064F770` (sub-vtable `0x0064F768`, 28 bytes, ClassDesc `0x006D8944`, RTTI string `0x0064F788` registered at `0x0063C2C8`)
  - Ctor: `0x004A3C60` (`__thiscall`, `ret 0x0C`: `arg1` = `{ const float* data; int32_t count; int32_t cap; }` copied via `0x004A39A0` in 12-byte `Vector3` strides into engine heap buffer at `[this+0x08]`, `arg2` -> `[this+0x18]`, `arg3` -> `[this+0x14]`)
  - Dtor: `0x004A3A10` (`__thiscall`, `ret 0`, frees `[this+0x08]` via `0x005EDED3`)
  - UI caller: `FlightAIControl::RoundPatrol` (`0x00546500`, `PushCommand` return address `0x00546579`)
- **Combat Stances, Wing Roles & Weapon Auto-Fire Toggle**:
  - `btHold` (`0x0051DD90`) -> `CommandStop(0)`; `btStop` (`0x0051DDE0`) -> `CommandStop(1)` (via `0x004F7990` -> `Flight::Stop` `0x0054FF60` -> `0x00546460`)
  - `FlightMember::SetRole`: `0x00548110` (`__thiscall`, `int32_t role` in `0..3`, HUD `btAssign` return address `0x005253B1` after `0x005253AC`)
  - `Flight::FindMemberByShip`: `0x00551BD0` (`__thiscall`, returns `FlightMember*`)
  - `Module::GetOwnerShip`: `0x0058C870` (`__thiscall`, returns owning `Ship*`)
  - Rocket launcher vtables (base ctor `0x005B4700`, all share `Enable` `0x005B39F0` at `+0x70`, `Disable` `0x005B3A00` at `+0x74`, `IsEnabled` `0x005B3A10` at `+0x78`, `+0x9EC enabled`, `+0x7A0 curAmmo` HUD read at `0x00526BAA`, clamp setter `0x005B51EA`):
    - `HomingRocket`: `0x006681F0`
    - `MIRVModule`: `0x00668320`
    - `RocketModule` (base): `0x00668470`
    - `SimpleRocket`: `0x00668670`
- **Special Actions (`Pilot + 0x6A0` map)**:
  - `SpecialAction::ConsumeCharge`: `0x005BA3D0` (decrements `+0xC0 charges`)
  - `SpecialAction::StartCooldown`: `0x005BA3F0` (writes `+0xCC cooldown` via `vtbl+0x50`)
  - `SpecialAction::TickCooldown`: `0x005BA400` (subtracts `dt` from `+0xCC cooldown`, clamps to `0.0f`)
- **Projectile & Missile Spawning**:
  - `GetGameApp()`: `0x0041E080` (`void* (__cdecl*)()`), `GameApp::GetProjectileManager()`: `0x0048F690` (`void* (__thiscall*)(void*)`)
  - `EngineRefPoint` (`0x24` bytes): `+0x00 float lastSoundTime`, `+0x04 void* parentNode` (`nullptr` = world space), `+0x08 float pos[3]`, `+0x14 float quat[4]`
    - `RefPoint::GetPosition`: `0x0041F050` (`float* (__thiscall*)(const void*, float outPos[3])`)
    - `RefPoint::GetOrientation`: `0x0041F0E0` (`float* (__thiscall*)(const void*, float outQuat[4])`)
  - `ProjectileManager::SpawnShot`: **`0x004B1F20`** (`int (__thiscall*)(void* projMgr, void* refPt, const float* dir, uint32_t a2, uint32_t a3, uint32_t shotClass, uint32_t visualIdx, uint32_t a6, float damage, uint32_t shooterEntId)`, `ret 0x24`) — centralized sink called by `SimpleBigGun`, `SmallGun`, `TurretModule`, and `WeaponBase`
  - `MissileLaunch`: **`0x005B7C50`** (`void* (__cdecl*)(const void* rocketDesc, void* ownerShip, const float* pos, const float* quat, float initSpeed, void* targetShip, uint32_t extraParam)`) — `rocketDesc` prototype names at `+0x88` (`const char* rocketName`), `+0x100` (`const char* guidanceName`), `+0x178` (`const char* warheadName`)
- **Intro Skip & Direct Level Boot**:
  - `GameStateMachine::SetState`: **`0x004B5C00`** (`int __thiscall SetState(void* fsm, int32_t state)`, where `fsm = WorldManager + 0x11C`; states `0x0A = LoadLevel`, `0x0B = MainMenu2`, `0x0C = IntroVideos` invoked at `0x00493749`)
  - `WorldManager::StartLevel`: **`0x00490090`** (`void __thiscall StartLevel(void* worldMgr, const char* levelName, int32_t flag)`); caller sets `[worldMgr + 0x16C] = 1`, calls `StartLevel(wm, levelName, 1)`, then `SetState(wm + 0x11C, 0x0A)`
  - `IntroVideos::OnEnter`: `0x004BC3E0` (loads `Data/VideoDescription/intro_videos.ini` + `VideoPlayer::Play @ 0x005C7BB0`)
  - `VFS::FileExists`: **`0x005C8570`** (`int __thiscall FileExists(void* vfs, const char* path)`, where `vfs = [g_Root + 0x08]`) — verifies loose `DATA\Scripts\<level>\level.lst` on disk
  - `WorldManager + 0x1B4`: `uint32_t bDisableCampaignBaseAndSave` (`1` for `level_0_01` / `level_0_02` and `mp_arena` — disables `B`, `F5`, `F8`)
  - `UIScreenStack::PushScreen`: **`0x004791B0`** (`void __thiscall PushScreen(void* uiStack, int32_t screenId, int32_t flag)`; `screenId = 5` is Campaign Base/Hangar screen triggered by `B`)
- **Mothership Recognition & Shared Co-op Loot**:
  - `PLAYER_MOTHERSHIP`: **`0x0065E5F0`** — Lua flight constant; putting the local player's Base ship (`MP_1001` on Host / `MP_2001` on Client) into `pGrp:CreateFlight(PLAYER_MOTHERSHIP)` is required for `GetPlayerMotherShip` (**`0x005668C0`** / **`0x00556E10`** / **`0x005491F0`**) to recognize docking, hangar repairs, Base HUD, and tractor-beam cargo pickup (`SetPlayerMotherShip @ 0x005939F0` is a no-op stub returning `1`)
  - `TractorBeam::Update`: **`0x004CD040`** (logs `#UI_CargoOnBoard @ 0x004CD34E` on salvage pickup)
  - `ModuleContainer`: inherits `Carcass` inside `CarcassList` (`0x006D99B0`), identifiable by `vtable == 0x00665890`; `Module*` stored at `+0x864`; `ctor @ 0x0059FE70`, `SetModule @ 0x005A02D0`, `vtbl[17]` = `SetPosition`, `vtbl[27]` = `Die @ 0x00597000`
  - `Module` XML property offsets: `short_name @ +0xD8` (value at `+0x108`), `mesh_name @ +0x2B8` (value at `+0x2E8`), `cost @ +0x418` (`XmlInt` vtable **`0x0066437C`**, `int32_t` value at `+0x448`)
  - `ModuleFactory::CreateFloatingModule`: **`0x0058E080`** (`ModuleContainer* __thiscall CreateFloatingModule(void* modFactory, const char* modName)`, where `modFactory = *(g_Root + 0x38)`); used by `PlaceModule` and `rescuePod` drops (`0x0059A449`, `0x0059B149`), while ship-death direct module drops occur at `0x005986D0` and `0x005A4567`

---

## Remaining Runtime Verification Items (Phase 1 / 2)

1. Confirm live `curShield`, `maxShield`, and `curEnergy` byte offsets on an active `Ship` instance (via `barShields` `0x00525E0A` / runtime inspection).
2. Capture vtable tag addresses for `CommandStop`, `CommandEscort`, and UI click-to-order call sites entering `0x005A4AA0` (`Ship CommandQueue::PushCommand`).
3. Confirm the exact `Fire()` virtual slot across `SimpleBigGun` (`0x00667D58`), `SmallGun` (`0x00667EC4`), and `TurretModule` so `Strict Puppet Client` can suppress autonomous local shots while replaying Host shot events.
4. Identify the Client-side `PhysicsBody` velocity/step suppression hook (likely in `0x00403A00..0x00404500` or `Timer::Update` sub-calls) for smooth snapshot interpolation.

## Main menu (`GameMainMenu2`) — found with radare2 (2025-12-11)
- **`GameMainMenu2::Show`: `0x004FE900`** (`__thiscall`, `ecx = this`). Loads `DATA\GUI\game_menus.def` and `DATA\GUI\MainMenu2.scr` (`[MainMenu2]`), stores the window at `this+0x1C`, `pMenuMM` at **`this+0x30`**, `pMenuSetting` at **`this+0x34`**. Error strings: `"LoadWindow ERROR: DATA\GUI\MainMenu2.scr [MainMenu2]"`, `"GameMainMenu2::Show - cannot load inter mission menu!!!"`.
- Menu widget (`GUIMenu`) item list lives at **`menu + 0x178`**. Item getter: `0x0053D440` (`__thiscall`, `ecx = menu+0x178`, `push idx`; result slot at `[ecx+0xC]`, the item pointer is `*slot`, null when out of range).
- Per-item fields: **`item+0x7C` = click handler** (plain no-arg function, `void __cdecl()`, uses the `g_Root` global `0x006DA200`), **`item+0x8C` = hover callback** (all items share `0x004FE140`, plays `GUI\Touch.wav`).
- `Show` assigns click handlers by **index** (`pMenuMM`): 0 `0x004FE270` Resume, 1 `0x004FDF70` New game, 2 `0x004FDE80` Tutorial, 3 `0x005003B0` Load game, 4 `0x004FDFC0` Credits. Index 5 (Quit) has no handler: it uses the data action `A_QUIT`. `pMenuSetting`: 0 `0x004FE020`, 1 `0x004FE080`, 2 `0x004FE0E0`.
- Handlers open screens via `UIScreenStack::PushScreen` (`0x004791B0`) on `g_Root->g_GameInterface + 0x8C` (`g_Root = [0x006DA200]`, `g_GameInterface = [g_Root+4]`): screen id `0x17` = Credits, `9` = Load game, `5` = Campaign base (hangar).
- **Plan for the Multiplayer entry:** ship a loose `DATA\GUI\MainMenu2.scr` with a new item inserted before Quit (`item_count=7`, caption `Multiplayer`), hook `0x004FE900`, call the original, then set `item(5)+0x7C` to our handler and `item(5)+0x8C = 0x004FE140`. Quit moves to index 6 and keeps its `A_QUIT` action.

## UI screens: factory, base class, loading a `.scr` (radare2, 2025-12-11)
- **Screen factory `0x004787B0`** (`__thiscall`, `ecx = screen list`, `[esp+4] = screenId`): `switch(id-1)` over ids **1..27** (jump table `0x00478C70`, `ja` -> default for larger ids). Each case does `operator new(size)` (`0x005ED030`) and calls the screen's ctor. Example: id `0x17` (Credits) = `new(0x38)` + ctor `0x004FC900`; id `0x0A`... see table. `PushScreen` (`0x004791B0`) first looks the id up in the live stack (`0x00478D00`: returns index, compares `screen+0x24`), otherwise calls the factory.
- **Screen base ctor `0x00478340`** (`this`, `id`): sets vtable `0x0064C3F8`, `+0x18 = 2`, **`+0x1C = window (GUIWindow*)`**, `+0x20 = 0`, **`+0x24 = screenId`**, `+0x28 = 0`. A concrete screen ctor then overwrites `[this]` with its own vtable (Credits: `0x00656108`), runs `0x00478720` (`this+0x1C = 0; call vtbl[+0x20]`).
- **Credits vtable `0x00656108`** (16 slots shown): `0x004FC970, 0x00510020, 0x004FC8A0, 0x005217A0, 0x00502DE0, 0x005101B0, 0x005217A0, 0x005939F0, 0x005217A0, 0x004FC830, 0x0051DA60, 0x004786D0, 0x005939F0, 0x005939F0, 0x004785F0, 0x00478640` (`0x005939F0` is the shared no-op stub returning 1). The slot that loads the window (`CreditsWindow::Show`, body near `0x004FCA00..0x004FCD00`) is still to be pinned down.
- **Load pattern (as in `CreditsWindow::Show` and `GameMainMenu2::Show`):** `0x00418620(path, nameStr, this)` → `0x00464690` (parse `.scr`; returns 0 on success) → `0x00463640` (create the `GUIWindow` for section name) → store at `this+0x1C` → `window->vtbl[+0x20](this)` (attach owner). Widgets are fetched with **`0x004669A0(window, "widgetName", 1)`**; widget vtbl `+0x38/+0x3C` set size, `GUIButton`/menu click handler at `widget+0x7C`.
- **Idea for a lobby screen:** hook the factory `0x004787B0` for a new id (e.g. `0x1C`), allocate `0x38` bytes, run the Credits ctor, set `+0x24 = 0x1C`, and swap in a private copy of the Credits vtable whose load slot calls the load pattern above with `DATA\GUI\SwMpLobby.scr`. `PushScreen(g_GameInterface+0x8C, 0x1C, 0)` then opens it. Not yet implemented or tested.

## GUI widgets, messages and text input (radare2 + runtime logging, 2025-12-11)
- **Widget lookup:** `GUIWindow::Find` `0x004669A0` (`__thiscall(window, const char* name, int recursive)`). Window = `screen+0x1C`; attach owner with `window->vtbl[8](screen)` (`+0x20`).
- **Common widget fields:** `+0x118` enabled, `+0x144` KeyInputEnabled, `+0x148` MouseInputEnabled (both are `.scr` keys), `+0x58` parent, click callback `+0x7C` (`void __cdecl(void* ownerScreen)`), hover callback `+0x8C`, vtbl `+0x2C` = `SetVisible(int)`, `+0x50` = `Enable(int)` (sets +0x144/+0x148 as well), `+0x7C` = `IsInside(Point)`.
- **EngString** (`0x40A5C0` ctor from `const char*`, `0x4035A0` dtor, `0x40A510` assign from another EngString): length+1 at `+8`, `char*` at `+0x1C`. A temp object of `0x100` bytes is enough.
- **GUIMenu items** are `GUIButton` objects (vtbl `0x0064C988`, size `0x240`). List at `menu+0x178` (`+0x08` = count, `list::Get` `0x0053D440`). The caption is a child `GUIText` at `*(item+0x16C)`, so it is changed like any other text. Click callback `item+0x7C`, hover callback `item+0x8C`. `vtbl[0x50/4](enabled)` greys an item out, `vtbl[0x2C/4](visible)` hides it.
- **Text control characters:** `|` in any GUI text is a line break. Replace it before showing player-supplied text.
- **Stretching panels:** `stretch=1` works only for textures whose `system.def` rects are anchored right/bottom (`edit_image`). `info_fon` is a fixed 600x500 picture.
- **Leaving a level:** the game itself calls `GameStateMachine::SetState` (`0x004B5C00`, `ecx = worldManager+0x11C`) with `0x0B`; the mod does the same to return to the lobby.
- **GUIEdit** (vtbl `0x0064CF80`): text EngString at `+0x16C` (so `char*` at `+0x188`), InputMask string `+0x218`, InvertMask `+0x23C`, MaxLength `+0x240`, caret index `+0x27C`, computed width/height `+0x154/+0x158`, `.scr` left/top `+0x128/+0x12C`. Do **not** set `width=` on an edit in a `.scr`: it is sized from its parent panel (the stock `pEdit` has no width).
- **Messages:** `GUIVisual::OnMessage` `0x00466C40`, `GUIEdit::OnMessage` `0x00481650` (handles `0x6004` only, forwards the rest). `0x6004` is sent **every frame** to all widgets of the active window (not only on keys). Mouse: `0x6005` carries the cursor (`msg[0x3C/4]` -> `0x460FA0` builds a Point in the game's virtual coordinates).
- **Keyboard input:** the edit's `0x6004` handler calls `Input::GetTypedChars` `0x00423BA0` (`GetKeyboardState` + `ToAscii`). **Every enabled edit gets every key**, and the first one in dispatch order consumes it, so a screen with several edits must emulate focus: keep `+0x144 = 0` on all but the focused edit (this is what the stock screens do by enabling only their single edit). `edit_image` panel colours used by the stock profile screen: active `0xFFC0E0E0`, idle `0xFF408080` (`Color::Color(argb)` `0x4075F0`, `ColorHolder::Set` `0x46C740` on `panel+0x168`).
- **Clicks on edits:** edits have no usable absolute rectangle for `IsInside`; hit-test the background `GUIPanel` instead.
- **GUI manager** (`0x418620()`): `+0x1C` = GameConsole window, `+0x48` = active window (`SetActive` `0x461460`), `+0x78` = focus. The key pump `0x461DB0` sends key messages to the console when it is active, otherwise to `+0x48`.

---

## Pilot XP, Perks, PlayerTeam & Inventory (Spike 1 Verified)

- **`EngineString` (4-byte handle)**:
  - `EngineString::ctor(const char*)`: **`0x00451890`** (`__thiscall`)
  - `EngineString::dtor()`: **`0x00451770`** (`__thiscall`)
  - `EngineString::c_str()`: **`0x00451880`** (`__thiscall`, returns `*(ptr + 0x1C)` or `nullptr`)
- **`TeamManager` & `PlayerTeam`**:
  - `g_TeamMgr = *(void**)(g_Root + 0x4C)`
  - `TeamManager::GetPlayerTeam`: **`0x00556E10`** (`void* __thiscall (void* teamMgr)`)
  - `PlayerTeam + 0x10C`: `int32_t credits` (confirmed in `Lua_GetPlayerCredits @ 0x005670E0`)
  - `PlayerTeam::GetMotherShip`: **`0x00548FE0`** (`void* __thiscall (void* playerTeam)`, reads `+0x14C`)
- **`Carcass` / `Ship`**:
  - `Carcass + 0x9C`: `EngineString name` (holds XML hull template name prior to `SetName()`, e.g. `mothership`, `excalibur_pl0`, `stormcrow_pl0`)
  - `Carcass + 0x37C`: `const char* flatImage` (`<flat_image>` UI icon name, e.g. `Excalibur_player` — NOT the XML hull template name)
  - `Carcass + 0xEE0`: `Inventory*` (`BigShip` cargo bay)
  - `Carcass + 0xF5C`: `BigShipHangar*` (`BigShip` fighter hangar)
  - `Ship::GetPilot`: **`0x005A1410`** (`void* __thiscall (void* ship)`)
- **`Pilot`, Experience & Passive Perks**:
  - `Pilot + 0x9C`: `EngineString pilotId`
  - `Pilot + 0x59C`: `float m_experience` (confirmed across `Pilot::AddExperience @ 0x004E5900`, `Pilot::LearnPerk @ 0x004E7650`, and PerkUI `0x00515208`)
  - `Pilot + 0x5AC`: `PilotPerks*` (`Pilot::GetPerks @ 0x004E5A10`)
  - `Pilot + 0x6A0`: embedded `SpecialActionManager` (active/special abilities)
  - `Pilot::GetSideName`: **`0x004E60E0`** (`const void* __thiscall (void* pilot)` -> `EngineString*`, confirmed in `Lua_Pilot_GetSide @ 0x00567790`)
  - `Pilot::AddExperience`: **`0x004E5900`** (`void __thiscall (void* pilot, float amount)`)
  - `Pilot::HasAnyPerk`: **`0x004E6570`** (`int __thiscall (void* pilot, const char* name)`)
  - `Pilot::LearnPerk`: **`0x004E7650`** / `Pilot::UnlearnPerk`: **`0x004E7760`**
  - `PilotPerks + 0x3C`: `uint8_t* perkNodesBase`, `+0x40`: `int32_t perkNodeCount`; each `PerkNode` stride **`0x4EC`**:
    - `node + 0x3C`: `EngineString m_name`
    - `node + 0x384`: `uint32_t m_acquired` (`!= 0` when learned; confirmed in `PilotPerks::HavePerk @ 0x004EC0C0`)
  - `PilotPerks::FindPerkByName`: **`0x004EC030`**, `PilotPerks::HavePerk`: **`0x004EC0C0`**, `PilotPerks::AcquirePerk`: **`0x004EC4A0`** (`int __thiscall (void* perks, const void* engineStringPtr)`)
- **Active Special-Action Perks (`SpecialActionDefManager` & `SpecialActionManager`)**:
  - `GetSpecialActionDefManager`: **`0x0048F600`** (`void* __cdecl ()`)
  - `[specDefMgr + 0x08]`: circular doubly-linked list sentinel (`node->next` at `+0x00`, `SpecialActionDef*` at `+0x08`):
    - `def->vtbl[0x14/4]()`: `uint32_t actionType`
    - `def->vtbl[0x20/4]()`: `int32_t level`
    - `def->vtbl[0x30/4]()`: `EngineString36*` (`const char*` at `+0x1C`)
  - `SpecialActionManager::FindByType`: **`0x005C1B20`** (`void* __thiscall (void* mgr, uint32_t actionType)`)
  - `SpecialActionManager::AddAction`: **`0x005C28E0`** (`int __thiscall (void* mgr, void* specialActionDef)`)
- **`Inventory` (`[mothership + 0xEE0]`)**:
  - `inv + 0x3C`: `EngineList` (seek via `kAddrListSeek @ 0x0053D440`), `+0x44`: `int32_t slotCount`, `+0x48`: `void* currentNode` (`slot = *(void**)currentNode`)
  - `InventorySlot`: `+0x3C` `void* itemObj` (alive if `*(int32_t*)(itemObj + 0x20) == 0`), `+0x70` `int32_t count`
  - On `itemObj`: XML name at `itemObj + 0x9C` (`EngineString`), `<flat_image>` at `itemObj + 0x37C`, missile pack size at `itemObj + 0x7A0` if rocket module (`itemObj` `+0x04` interface `vtbl[1](0x15) != 0`)
  - `Inventory::AddModule`: **`0x0059D290`** (`int __thiscall (void* inv, const char* name, int32_t count)`)
  - `Inventory::AddShip`: **`0x0059DB20`** (`int __thiscall (void* inv, const char* hullName, int32_t count)`)

---

## Rescue Pods & Pilot Ejection (Spike 2 Verified)

- **Fighter / Ship Ejection**:
  - `Fighter::TryEject`: **`0x0059A3A0`** (wrapper `0x0059A770` in vtable `0x006651A0`)
  - `Ship::TryEject`: **`0x0059B0A0`** (wrapper `0x0059B490` in vtable `0x006653A0`)
  - Calls Lua `Case_Eject(pilotId)` (`1.0f` = eject in rescue pod, `2.0f` = instant death, `3.0f` = instant backup to base).
  - **Vanilla `Data/Scripts/AI/Case_Eject.script` gotcha**: only returns `1` deterministically for `pilot:GetSide() == "Player"`; for any other side (including Partner `"MP_Ally_Team"` on Host), vanilla rolls `RANDF(100) < 30` and kills the pilot 70% of the time. Co-op Lua init must override `Case_Eject` to treat both `"Player"` and `"MP_Ally_Team"` symmetrically.
  - On `1.0f`: spawns `ModuleFactory::CreateFloatingModule("rescuePod") @ 0x0058E080` -> `ModuleContainer*`, fetches `*(mc + 0x864)` (`RescuePodModule*`), binds pilot via `IRescuePod::SetPilot @ 0x005AD670(mod + 0x4D0, pilot)`, detaches pilot from destroyed ship (`0x005A20B0(0)`), and calls `Pilot::SetState @ 0x004E57A0(pilot, 2)` (`2` = in rescue pod).
- **`RescuePodModule`** (size `0x5C8`, main vtable **`0x00667278`**):
  - `+0x4D0`: embedded `IRescuePod` interface, vtable **`0x006671F4`**:
    - `[0] (+0x00)`: `IRescuePod::SetPilot @ 0x005AD670` (`void __thiscall (void* iRescuePod, void* pilot)`) — sets `*(mod + 0x4D4) = pilot`, copies callsign (`pilot + 0xDC`) to `+0x550` (`const char*` at `+0x59C`) and `pilotId` (`pilot + 0x9C`) to `+0x4D8` (`const char*` at `+0x524`).
    - `[1] (+0x04)`: `IRescuePod::GetPilot @ 0x004F0FC0` (`void* __thiscall (void* iRescuePod)`).
    - `[2] (+0x08)`: `IRescuePod::DetachPilot @ 0x005AD230` (`void* __thiscall (void* iRescuePod)`) — releases and zeroes `*(mod + 0x4D4)` so subsequent module destruction does not trigger `Case_RescuePodDestruction` or kill the pilot.
  - `+0x4D4`: `Pilot* m_pilot` (alive iff `m_pilot != nullptr && *(int32_t*)(m_pilot + 0x20) == 0`).
  - `+0x524`: `const char* pilotName` (`pilotId`).
  - `+0x59C`: `const char* pilotCallsign`.
  - `RescuePodModule::OnDestruction`: **`0x005AD270`** (`void __thiscall (void* rescuePodMod)`) — called from `RescuePodModule::Destroy @ 0x005AD580` (`ModuleContainer::Die @ 0x00597000` -> `ModuleContainer::OnDestroy @ 0x005A0220`) and destructor `0x005AD4C0`. If `m_pilot` is live, invokes Lua `Case_RescuePodDestruction(pilotId)`.
  - **Vanilla `Data/Scripts/AI/Case_RescuePodDestruction.script` gotcha**: returns `(pilot:GetSide() == "Player")`, sparing `"Player"` heroes in vanilla; our hook on `0x005AD270` acts as the authoritative combat permadeath trigger (`dead=1` in `FleetProfile`).
- **Rescue Pod Pickup & Combat Damage**:
  - `TractorBeam::Update @ 0x004CD040` passes picked-up `ModuleContainer` via `Inventory::AddModuleContainer @ 0x0059DBB0` -> `ModuleContainer::DetachModule @ 0x0059FFA0` -> `Inventory::AddItem @ 0x0059D980` -> type `0x2A` **`Inventory::AddRescuePod @ 0x0059D720`** (`int __thiscall (void* inv, void* rescuePodMod)`).
  - Inside `Inventory::AddRescuePod @ 0x0059D720`: local `"Player"` pilots are detached, module destroyed (`0x0048EB70` on `mod + 0x1C`), restored via `Pilot::SetState(pilot, 1) @ 0x004E57A0` and `pilot->GetFlight(0x004E6030)->GetGroup(0x00551CF0)->Notify(0x00548110(pilot, 4))`. Non-`"Player"` pilots (including Partner `"MP_Ally_Team"`) fall into prisoner cargo branch `0x0059D820`, so Host hook intercepts `"MP_Ally_Team"` pods before vanilla.
  - `ModuleContainer` (`vtable = 0x00665890`) inherits `Carcass::ApplyDamage @ 0x00592FE0` (`curHP` at `+0xD0`, calling `Carcass::Die @ 0x00597000` when `curHP <= 0`).

---

## Flight Helpers Note

- **`0x00550010`** is `Flight::IsVisibleForSide(const char* sideName)` (NOT `Flight::SetFormation`). The mistaken `kAddrFlightSetFormation` call in `ApplyRemoteFlightGroupSEH` was removed in PR #23.

---

## Screen Stack, `GameWindow2` & In-Game Log

- **`GetInterfaceManager`**: `0x00461170` (returns `g_Root->+0x04`; asserts if `g_Root` or `g_Root+0x04` is null, so callers in hooks read `g_Root+0x04` directly with null checks).
- **`InterfaceManager::OutputToScreenLog(const char* textCp1250, float duration)`**: **`0x004F0D30`** (`__thiscall`, `this = InterfaceManager*`). Calls `ScreenList::FindById(0x0F)` at `this + 0x8C`; safely returns if `GameWindow2` is not active.
- **`ScreenList::FindById(int32_t id)`**: **`0x00478D50`** (`__thiscall`, `this = InterfaceManager + 0x8C`).
- **`GameWindow2::OutputToScreenLog(const char* textCp1250, float duration)`**: **`0x0051EA70`** (`__thiscall`, `this = GameWindow2*`). Dispatches to `[this + 0x50]` (`GUIScreenLog`) and logs into player game log (`txtGameLog` / `pGameLog`).
- **`GameWindow2`**: screen ID **`0x0F`**, vtable **`0x0065A060`**, ctor **`0x0051E320`**.
  - Base screen vtable (`0x0064C3F8`) pause behavior lives in **slot 9** (`+0x24`, `0x00478490`, calls `0x0048FCF0` to increment pause refcount and call `SetPause(0)`) and **slot 10** (`+0x28`, `0x00478540`, calls `0x0048FD80` to decrement pause refcount and restore the saved mode). When popping a screen, `GameWindow2` re-runs slot 9 (`0x0051D9B0`), briefly toggling pause. `MissionChatWindow` (`0x1D`) wraps slots 9 and 10 with `g_ignoreScreenPause` (cleared on next `lobby::Tick()` once chat is closed) so `Hook_SetPause` ignores chat-driven pause transitions without breaking the engine's pause refcount.
  - Slots **`+0x30`** (slot 12) and **`+0x34`** (slot 13) default to `0x005939F0` (`return 1`); overridden to return `0` on `MissionChatWindow` (`0x1D`) so `GameWindow2` stays visible behind the overlay.

---

## `PortalGlow` & `SceneEntityMgr` Bucket `0x11`

- **`Lua_CreatePortalGlow`**: **`0x005671C0`** (also invoked by `Portal::Start` @ **`0x00573460`**).
- **`PortalGlow`**: vtable **`0x0065CCE4`**, ctor **`0x005456B0`**, dtor **`0x00545880`**, scalar_dtor **`0x00545990`**, `Update` **`0x00545EA0`**, state handlers `State0/State1/State2` (**`0x00545AB0`**, **`0x005455D0`**, **`0x005459B0`**).
  - Registered in `SceneEntityMgr` (`g_Root + 0x18`) bucket **`0x11`** at offset **`+0x54`** (`0x10 + 0x11 * 4`).
  - `State0` allocates 3D glow nodes at `[+0x40]`, `[+0x44]`, `[+0x48]` and attaches them to `g_SceneRoot` (`[0x6d46ec] + 0x20c`).
  - `owner` (`[+0x3c]`) is `nullptr` and `vtable[4]` (`+0x10`) is a no-op (`0x005217A0`), so `PortalGlow` survives `SetState(kStateMainMenu)` / `SetState(kStateLoadLevel)` while the scene graph frees its 3D nodes — causing a rematch UAF crash (`0x00402AB9`, write to `0x006449B0`, `ecx = 0x00644964`).
- **`Bucket::DeleteMarkedEntities`**: **`0x00428360`** (`__thiscall`, deletes all entities in bucket with `[entity + 0x10] != 0`, advancing iterator safely across `EffectBase::Unlink` **`0x00427160`**).

---

## Hangar, Pilot Assignment & Inventory Helpers

- **`Carcass::SetName`**: `vtable[8]` (`+0x20`, `void __thiscall (void* carcass, const char* name)`).
- **`Ship::AssignPilot`**: **`0x005A20B0`** (`void __thiscall (void* ship, void* pilot)`).
- **`InventoryList::EraseAndDeleteSlot`**: **`0x0059CC00`** (`void __thiscall (void* invList, void* slot)`). Clear cached selection `*(int32_t*)(inv + 0x54) = -1` after removing a slot.
- **`BigShipHangar`** (`[mothership + 0xF5C]`): `+0x70` = `int32_t slotCapacity`, `+0x7C` = `void** slotShipArray`. Release old refcount via `0x0049CB40` (`ship + 0x1C`) when clearing a slot directly.



