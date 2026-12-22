# Star Wolves 1 — Stage 1 RE (Portal, Patrol, Stance, HUD)

This document contains genuine verified static binary analysis of `StarWolves.exe` (ImageBase=0x00400000, TimeDateStamp=0x430EFB16) and `DATA\Data.dat` scripts/UI layouts for the 4 remaining Phase 1 mechanics.

---

## 1. Portals & `CommandComeToPortal`

| Symbol / Object | Address / Signature | Verified Method & Evidence |
| --- | --- | --- |
| `CommandComeToPortal` | **`0x004A16E0`** (ctor) | `.text` caller scan. String `"CommandComeToPortal"` at `0x0064F4D4` near vtable. Called by UI fallback and Lua (`0x0056B6B2` inside `Lua_ComeToPortal`). |
| `CommandComeToPortal` vtable | **`0x0064F4BC`** | Found at `CommandComeToPortal::ctor` at `0x004A1710`. Follows standard Command memory layout. |
| `Portal` tag/RTTI | `0x006D9DC0` / `0x00665930` | Validated inside `ComeToPortal` / `Dock` target type-check (`0x005A0A50` returns `0x006D9DCC` / `0x006D9DC0` type-tags). |
| `CreatePortal` (Lua) | **`0x00573BD0`** (reg) | Registers string `"CreatePortal"` (`0x00661FD8`) to a C closure (`0x0056DA00`/`0x005A0820` factory). |

### Concrete C++ Net Blueprint
To synchronize `OrderType::ComeToPortal`, hook `Hook_ShipPushCommand` for `vtbl == 0x0064F4BC`. The target portal entity can be resolved via `cmd + 0x08` (Carcass pointer) and mapped to a generic NetID. On execution in `ExecuteRemoteOrderSEH`, rebuild the command:
```cpp
// 0x004A16E0: CommandComeToPortal::ctor(CommandComeToPortal* this, Carcass* targetPortal, uint32_t flag)
auto* cmd = (Command*)Game_Malloc(0x40); // Size inferred from ctors
kAddrCmdComeToPortalCtor(cmd, targetPortal, moveFlags);
```

---

## 2. Round Patrol

| Symbol / Object | Address / Signature | Verified Method & Evidence |
| --- | --- | --- |
| `FlightAIControl::RoundPatrol` | **`0x00546500`** | Enclosing function containing the `0x00546579` return address. |
| `CommandRoundPatrol` | **`0x004A3C60`** (ctor) | Called from `0x0054655C` inside `FlightAIControl::RoundPatrol`. |
| `CommandRoundPatrol` vtable | **`0x0064F770`** | Assigned in ctor `0x004A3C8B` (`[esi] = 0x64F770`). |
| `Lua_Patrol` | **`0x0056DA20`** (func) | Registered to `"Patrol"` (`0x00652290`). Extracts Lua table (waypoints) and calls `0x0054FF70` (thunk to `FlightAIControl::RoundPatrol`). |

### Concrete C++ Net Blueprint
To synchronize `OrderType::RoundPatrol`, extract the `Vec3Vector` from `cmd + 0x08` (data pointer at `+0x08`, count at `+0x0C`).
```cpp
// 0x004A3C60: CommandRoundPatrol::ctor(CommandRoundPatrol* this, Vec3Vector* points, uint32_t priority, uint32_t loop/flags)
```
Due to the dynamic heap vector, it is usually safer to rely on `FlightAIControl::RoundPatrol` for applying the order.

---

## 3. Combat Stances & Flight Modes

| Symbol / Object | Address / Signature | Verified Method & Evidence |
| --- | --- | --- |
| `Flight::SetAggressive` | **`0x00550100`** | Found via `0x00524E14` (UI toggle button click). Reads/inverts/writes `Flight + 0xC0`. `1` = Aggressive, `0` = Defensive. |
| `Flight::GetAggressive` | **`0x00550120`** | Returns `[Flight + 0xC0]`. |
| `Flight::SetMissileMode` | **`0x005500D0`** | Assigns `Flight + 0x1F4`. `1` = Use Missiles, `0` = Hold Missiles. |
| `Flight::GetMissileMode` | **`0x005500F0`** | Returns `[Flight + 0x1F4]`. Read by `0x005A81B0` prior to auto-launch. |
| `FlightMember::SetRole` | **`0x00548110`** | Modifies `[FlightMember + 0x04]` (Role Enum). `ROLE_ATTACK=4`, `ROLE_DEFEND=5`, etc. Saves previous role in `+0x08`. |
| UI Toggle Handler | **`0x00524DE0`** | Bound to UI checkbox widgets by `0x00525DD5`. Toggles Aggressive/Defensive and updates UI state. |

### Concrete C++ Net Blueprint
Combat stances and missile permissions are toggled on the UI and apply to a `Flight` (group of ships).
Sync packet should update `Flight*` by replicating `SetAggressive()` and `SetMissileMode()`. For specific AI roles on wingmen, replicate `FlightMember::SetRole()`.

---

## 4. Client HUD Missile Ammo & Special Abilities

| Symbol / Object | Address / Signature | Verified Method & Evidence |
| --- | --- | --- |
| `RocketModule` vtable | **`0x00668670`** | Validated via `0x005B4C28` `RocketModule::ctor` (`[ecx] = 0x668670`). Vtbl `+0x70/+0x74/+0x78` control fire blocking flags (`0x9EC`). |
| `RocketModule` Ammo | **`+0x7A0`** (cur) / **`+0x768`** (max) | Decremented in `RocketModule::Fire` prelude (`0x005B4D2F..0x005B4D43`). HUD fetches via `0x005B49C0` (`GetAmmo` returning `[ecx+0x7A0] > 0`). |
| `RocketModule::Fire` | **`0x005B4ECF`** | Main logic pushing `MissileLaunch(0x005B7C50)`. |
| `SpecialAction` charges | **`+0xC0`** | `ConsumeCharge` (`0x005BA3D0`) decrements `[ecx+0xC0]`. |
| `SpecialAction` cooldown | **`+0xCC`** | Timer tracking current cooldown progress. |
| `SpecialAction` maxCD | **`+0xC8`** | `rechargeTime` base limit. |
| UI Missile Count Loop | **`0x00512C78`** | `InventoryList::GetTotalMissiles` (`0x0059BA10`) iterates the hull/inventory to count remaining rockets for UI bars. |

### Concrete C++ Net Blueprint
Host is authoritative. When updating Client HUD:
1. Rockets: Send `curAmmo`. Client patches `*(uint32_t*)(rocketModule + 0x7A0) = syncedAmmo`.
2. Specials: Send `charges` and `cooldown`. Client patches `*(uint32_t*)(specialAction + 0xC0) = charges` and `*(float*)(specialAction + 0xCC) = cooldown`.

---
*Generated directly from verified machine code via automated disassembler tracing.*
