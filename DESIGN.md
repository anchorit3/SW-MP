# StarWolvesMP — Multiplayer Mod Architecture & Roadmap

A standalone C++20 x86 DLL mod (`sw_mp.dll`) adding **1v1 Skirmish Arena Multiplayer** to **Star Wolves (2004)** (`StarWolves.exe`, `TimeDateStamp=0x430EFB16`) via MinHook + ENet — without modifying `StarWolves.exe` and kept strictly separate from the `d:\StarWolvesDX11` DX12/DXR renderer.

---

## Core Design Decisions

| Component | Decision |
| --- | --- |
| **Target Executable** | Original `StarWolves.exe` (`TimeDateStamp=0x430EFB16`, `ImageBase=0x00400000`, `SizeOfImage=0x00312000`) |
| **Repository & Binary** | Standalone repo `d:\StarWolvesMP` building x86 `sw_mp.dll` (C++20, CMake, MinHook, ENet), optionally loaded or paired with a Dear ImGui lobby/status panel |
| **MVP Mode (Vertical Slice)** | **1v1 Skirmish Arena** — 1 dedicated Lua arena map with fixed starting fleets (e.g., 1 Mothership + 4 Fighters per side), deliberately bypassing campaign progression, hangar UI, dialogues, cutscenes, and save/load |
| **Native UI Ownership (Mirrored Sides)** | Host spawns Fleet 1 as `Player` and Fleet 2 as `Enemy` (with Enemy AI suppressed); Client spawns Fleet 2 as local `Player` and Fleet 1 as `Enemy`. Both players keep 100% native HUD, squad icons, marquee box selection, and tactical RMB orders |
| **Simulation & Sync Model** | **Host-Authoritative + Strict Puppet Client** — Host runs authoritative ODE physics, AI, weapon fire, missiles, damage, shields, and destruction |
| **Shared Active Pause & Speed** | Both players can toggle Spacebar active pause and time scale (`1x`/`2x`/`4x`) via hooked `WorldManager::SetPause(int mode)` (`0x0048FC00`), with an on-screen indicator showing who toggled pause |
| **Network Transport** | **ENet** (UDP reliable + unreliable channels for LAN / direct IP / ZeroTier / Radmin) behind an abstract `INetTransport` interface so Valve `GameNetworkingSockets` / Steam Lobby can be dropped in later |
| **Local Dev Workflow (2 Instances)** | Confirmed zero named-mutex or `FindWindowA` single-instance lock in `StarWolves.exe` — run two windowed instances side-by-side on `127.0.0.1` |

---

## Architecture: Host-Authoritative + Strict Puppet Client

```text
  [HOST: StarWolves.exe + sw_mp.dll]                [CLIENT: StarWolves.exe + sw_mp.dll]
  - Fleet 1 = Player, Fleet 2 = Enemy (AI off)      - Fleet 2 = Player, Fleet 1 = Enemy (Puppet)
  - Runs ODE physics, combat, HP, shields, kills    - Suppresses local AI / auto-fire / damage
  - Hooks: SetPause, PushCommand, WeaponFire,       - Interpolates pos/quat/vel from Host @ 20-30Hz
           MissileLaunch, Die/Destroy               - Spawns visual shots/missiles from Host events
                                                    - Forwards player Commands + SetPause to Host
        <========= ENet UDP (INetTransport) =========>
           Unreliable ch0 @ 20-30 Hz: ShipSnapshot (netId, pos, quat, vel, hp, shield, energy)
           Reliable   ch1           : ShipSpawn, PlayerOrder, SetPause, WeaponFire,
                                      MissileSpawn, ShipDestroy, MatchState
```

### Why Mirrored Sides + Strict Puppet Client Works Cleanly
1. **Zero UI reverse-engineering for order widgets**: Because each client owns its fleet under the local `Player` team, native formation hotkeys, right-click move/attack cursors, missile buttons, and minimap icons work automatically.
2. **Zero simulation desyncs**: ODE + x87 FPU drift never splits the match into two different realities; Host HP/shield/death state is always truth.
3. **Deterministic Entity Mapping (`netId`)**: Both Host and Client create the arena from the same Lua setup table and assign matching `uint32_t netId` values (mapped directly to each instance's `ObjectRegistry` ID).

---

## Development Roadmap (Phases 0–4)

### Phase 0 — Project Scaffold, Transport & Dual-Instance Harness
- Initialize CMake x86 C++20 project at `d:\StarWolvesMP` (`sw_mp.dll`, `MinHook`, `ENet`, `INetTransport`).
- Wire `sw_mp.dll` loading and dual-window localhost launch script (`127.0.0.1`).
- Implement ImGui **Multiplayer** window (Host / Join IP / Status / RTT Ping / Chat).
- **First live network milestone**: hook `WorldManager::SetPause` (`0x0048FC00`) so pressing Spacebar or `1x/2x/4x` in Window 1 immediately pauses/unpauses Window 2.

### Phase 1 — Runtime Pointer & Combat Verification (Live Inspection)
- Log and verify live `Carcass` / `Ship` structs in an active skirmish battle:
  - Read `entityId` (`+0x94`), `bDead` (`+0x20`), `curHP` (`+0xD0`), `maxHP` (`+0x3D8`), position (`0x00592530`), orientation (`0x00592F80`).
  - Confirm exact offsets for `curShield` / `maxShield` / `curEnergy`, `CommandStop` / `CommandEscort` tags, and weapon `Fire()` virtual slots for `SimpleBigGun`, `SmallGun`, `TurretModule`, and `RocketModule`.

### Phase 2 — Skirmish Arena, Mirrored Sides & Movement Sync
- Build minimal Lua Skirmish Arena launcher (`g_LuaState` `0x006D9AD4`) spawning Fleet 1 and Fleet 2 with mirrored sides.
- Capture player orders (`CommandMove`, `CommandAttack`, `CommandStop`, `CommandEscort`) via `CommandQueue::PushCommand` (`+0x4C0`, `vtable + 0x10`) on Client and replay them on Host.
- Freeze/override Client ship transforms using 20–30 Hz interpolated Host snapshots (`SetPosition` `vtable + 0x44`, `SetOrientation` `vtable + 0x48`).
- **Playable Milestone 1**: Two players fly opposing fleets in real time with shared active pause and zero combat desyncs.

### Phase 3 — Strict Puppet Combat Sync
- Suppress Client local damage (`Ship::ApplyDamage` `0x005A31B0` / `Carcass::ApplyDamage` `0x00592FE0`), local auto-firing, and autonomous weapon targeting.
- Sync weapon bolts (`SmallGun`, `SimpleBigGun`, `TurretModule`), missiles (`RocketModule::Fire` `0x005B4ECF` / `MissileLaunch` `0x005B7C50`), shield/HP updates, and `Die` (`vtable + 0x6C`) explosions cleanly from Host to Client.
- **Playable Milestone 2**: Complete 1v1 skirmish combat loop.

### Phase 4 — MVP Polish & Future Expansion
- Victory/defeat detection + quick arena rematch reset.
- Disconnect/timeout handling + pre-match fleet preset selector in ImGui lobby.
- Future: Valve `GameNetworkingSockets` backend under `INetTransport`, 2v2 / Co-op vs AI waves, and custom fleet point-buy builder.
