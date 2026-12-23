# Star Wolves 1 — Stage 1 RE (Portal, Patrol, Stance, HUD)

Static binary analysis of `StarWolves.exe` (`ImageBase=0x00400000`, `TimeDateStamp=0x430EFB16`) for the 4 remaining Phase 1 mechanics from `docs/ROADMAP.md`.

**Verification scope:** addresses, vtables, prologues, `ret` stack cleanup, and field offsets below were checked against `.text`/`.rdata` bytes in `StarWolves.exe`. Runtime behaviors (packet ordering, UI refresh triggers, client-side physics side effects) still need live verification in-game once hooked.

---

## 1. Portals & `CommandComeToPortal`

| Symbol / Object | Address / Signature | Static Evidence |
| --- | --- | --- |
| `CommandComeToPortal::ctor` | **`0x004A16E0`** (`void __thiscall (void* self, Carcass* targetPortal)`) | String `"CommandComeToPortal"` at `0x0064F4D4`. Function ends with `ret 4` (`C2 04 00`) at **`0x004A173E`** (1 argument, NOT 2). Already declared in `src/hooks/MpHooks.cpp:53` as `kAddrCmdComeToHangarCtor` — unify the symbol name during integration. |
| `CommandComeToPortal` vtable | **`0x0064F4BC`** | Assigned inside `CommandComeToPortal::ctor` at `0x004A1710`. |
| `Portal` tag/RTTI | `0x006D9DC0` / `0x00665930` | Checked during target type validation (`0x005A0A50` returns `0x006D9DCC` / `0x006D9DC0` tags). |
| `CreatePortal` (Lua reg) | **`0x00573BE6..0x00573BF4`** | `68 60 23 57 00` (`push 0x00572360`) + `68 D8 1F 66 00` (`push "CreatePortal"` at `0x00661FD8`) + `E8 6B BF FE FF` (`call RegisterGlobalLuaFunc @ 0x0055FB60`). |
| `Lua_CreatePortal` | **`0x00572360`** | Lua C closure registered by `0x00573BE6`. Prologue: `83 EC 38 56 8B 74 24 40 ...`. |

### Concrete C++ Net Blueprint
Hook `Hook_ShipPushCommand` for `vtbl == 0x0064F4BC`. Resolve the target portal entity via `cmd + 0x08` (`Carcass*`) and map it to a NetID. On execution in `ExecuteRemoteOrderSEH`, invoke the **1-argument** constructor (do NOT pass a second `moveFlags` argument — `ret 4` cleans only 1 pointer):
```cpp
// 0x004A16E0: void __thiscall CommandComeToPortal_ctor(void* self, void* targetPortal)
using FnCmdComeToPortalCtor = void* (__thiscall*)(void* self, void* targetPortal);
auto* cmd = static_cast<uint8_t*>(Game_Malloc(0x40));
reinterpret_cast<FnCmdComeToPortalCtor>(0x004A16E0)(cmd, targetPortal);
```

---

## 2. Round Patrol

| Symbol / Object | Address / Signature | Static Evidence |
| --- | --- | --- |
| `FlightAIControl::RoundPatrol` | **`0x00546500`** | Enclosing function containing the `0x00546579` return address. |
| `CommandRoundPatrol::ctor` | **`0x004A3C60`** | Called from `0x0054655C` inside `FlightAIControl::RoundPatrol`. |
| `CommandRoundPatrol` vtable | **`0x0064F770`** | Assigned in ctor `0x004A3C8B` (`[esi] = 0x64F770`). |
| `Lua_Patrol` | **`0x0056DA20`** | Registered to `"Patrol"` (`0x00652290`). Extracts Lua waypoint table and calls `0x0054FF70` (thunk to `FlightAIControl::RoundPatrol`). |

### Concrete C++ Net Blueprint
Extract waypoint `Vec3` entries from the dynamic vector at `cmd + 0x08` (data pointer at `+0x08`, count at `+0x0C`). Do not overwrite the heap vector in place; rebuild the order via `FlightAIControl::RoundPatrol` (`0x00546500`) after validating waypoint count.

---

## 3. Combat Stances & Flight Modes

| Symbol / Object | Address / Signature | Static Evidence |
| --- | --- | --- |
| `Flight::ToggleAggressive` | **`0x00550100`** (`void __thiscall (void* flight)`) | **Zero-argument toggle** (`8B 91 C0 00 00 00 33 C0 85 D2 0F 94 C0 89 81 C0 00 00 00 C3`): reads `[ecx + 0xC0]`, flips `0 <-> 1`, writes back. Called from UI toggle handler `0x00524E14`. |
| `Flight::GetAggressive` | **`0x00550120`** (`int __thiscall (void* flight)`) | Returns `[Flight + 0xC0]` (`1` = Aggressive, `0` = Defensive). |
| `Flight::SetMissileMode` | **`0x005500D0`** | Assigns `Flight + 0x1F4` (`1` = Use Missiles, `0` = Hold Missiles). |
| `Flight::GetMissileMode` | **`0x005500F0`** | Returns `[Flight + 0x1F4]`. Read at `0x005A81B0` prior to auto-launch. |
| `PilotSlot::SetStatus` | **`0x00548110`** (`void __thiscall (void* slot, int32_t status)`) | Same address already named `kAddrPilotSlotSetStatus` in `src/hooks/EscapePodHooks.cpp:45`. Writes `[slot + 0x04]` (status/role enum, saving previous value at `+0x08`). |
| UI Toggle Handler | **`0x00524DE0`** | Bound to UI checkbox widgets by `0x00525DD5`. Toggles Aggressive/Defensive and updates UI state. |

### Concrete C++ Net Blueprint
Because `0x00550100` is a **toggle** (not a setter), never call it unconditionally on packet receipt — repeated or reordered packets would invert the stance. Always compare against the Host state first:
```cpp
if (Flight_GetAggressive(flight) != desiredAggressive) {
    Flight_ToggleAggressive(flight);
}
Flight_SetMissileMode(flight, desiredUseMissiles);
```
Needs live runtime confirmation: whether toggling `Flight + 0xC0` / `Flight + 0x1F4` requires forcing a HUD button refresh on the Client.

---

## 4. Client HUD Missile Ammo & Special Abilities

| Symbol / Object | Address / Signature | Static Evidence |
| --- | --- | --- |
| `RocketModule::ctor` | **`0x005B5410`** | Writes vtable `0x00668670` at **`0x005B542B`** (`C7 01 70 86 66 00`). Note: `0x005B4C28` is the tail `ret 4` of a different function, not the ctor. |
| `RocketModule` vtable | **`0x00668670`** | Vtbl slots `+0x70/+0x74/+0x78` control fire-blocking flags (`0x9EC`). |
| `RocketModule` Ammo | **`+0x7A0`** (cur) / **`+0x768`** (max) | Decremented in fire prelude (`0x005B4D2F..0x005B4D43`). HUD helper `0x005B49C0` checks `[ecx + 0x7A0] > 0`. |
| `RocketModule::Fire` (enclosing func) | **`0x005B4E30`** (`83 EC 28 56 8B F1 ...`) | **`0x005B4ECF` is mid-function** (near the `MissileLaunch @ 0x005B7C50` call) and must NOT be used directly as a MinHook detour target. Hook the function entry `0x005B4E30` or the already-verified `MissileLaunch @ 0x005B7C50`. |
| `SpecialAction` charges | **`+0xC0`** | `ConsumeCharge` (`0x005BA3D0`) decrements `[ecx + 0xC0]` if `> 0`. |
| `SpecialAction` cooldown | **`+0xCC`** (cur) / **`+0xC8`** (maxCD) | Runtime cooldown timer and base recharge limit. |
| UI Missile Count Loop | **`0x00512C78`** | `InventoryList::GetTotalMissiles` (`0x0059BA10`) iterates hull/inventory to compute HUD rocket bars. |

### Concrete C++ Net Blueprint
Host is authoritative:
1. Rockets: send `curAmmo`; Client writes `*(uint32_t*)(rocketModule + 0x7A0) = syncedAmmo` (verify in-game whether HUD refreshes automatically on next tick).
2. Specials: send `charges` and `cooldown`; Client writes `*(uint32_t*)(specialAction + 0xC0) = charges` and `*(float*)(specialAction + 0xCC) = cooldown`.
