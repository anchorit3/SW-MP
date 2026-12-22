# Active Pause Integration Guide

This guide documents how to wire `swmp::ActivePauseController` (`src/hooks/ActivePauseController.h` / `.cpp`) into `MpHooks`, `MpSession`, and the HUD overlay after `origin/in-game-lobby` merges.

## Verified `WorldManager::SetPause` Facts (`StarWolves.exe`)

Verified read-only against `StarWolves.exe` (`ImageBase = 0x00400000`):

- **Address**: `0x0048FC00` (`__thiscall`, `this = WorldManager*`, stack arg `int32_t mode`, `ret 4`).
- **Prologue bytes (`0x0048FC00..0x0048FC10`)**:
  `56 8B F1 8B 46 04 57 8B 7C 24 0C 3B C7 0F 84 C3 00 00 00`
  (`push esi; mov esi, ecx; mov eax, [esi+0x04]; push edi; mov edi, [esp+0x0C]; cmp eax, edi; je 0x0048FCD6` — early-out when `mode == *(int*)(this + 0x04)`).
- **Pause flag**: `*(uint32_t*)(this + 0x18)` is toggled between `1` (paused) and `0` (running).
- **Jump table (`0x0048FCDC`)** for `mode` in `0..3` (writes timer state at `timer + 0x04` and float time scale at `timer + 0x08`):

| Mode | Target VA | `timer + 0x04` | `timer + 0x08` (float) | Meaning |
| --- | --- | --- | --- | --- |
| `0` | `0x0048FC5E` | `1` | `0.0f` (`0x00000000`) | Paused |
| `1` | `0x0048FC83` | `0` | `1.0f` (`0x3F800000`) | 1x |
| `2` | `0x0048FCA8` | `2` | `2.0f` (`0x40000000`) | 2x |
| `3` | `0x0048FCB6` | `2` | `4.0f` (`0x40800000`) | 4x |

`SetPause` is the single centralized entry point (26 callers covering Spacebar, speed hotkeys, HUD buttons, and Lua `Pause`).

## Recommended Ownership

Hold one controller instance protected by the pause/session mutex (or on the main game thread):

```cpp
#include "hooks/ActivePauseController.h"

namespace {
swmp::ActivePauseController g_pauseController;
}
```

Reset it on match start / arena load / disconnect:

```cpp
g_pauseController.Reset(swmp::kPauseMode1x);
```

## Wiring Into `MpHooks::Hook_SetPause` (`0x0048FC00`)

Replace direct forwarding of `mode` in `Hook_SetPause` with a controller check so rapid local double-toggles (within 500 ms) are suppressed before mutating engine state or sending packets:

```cpp
void __fastcall Hook_SetPause(void* ecx, void*, int32_t mode) {
    g_worldMgr = ecx;

    if (g_applyingRemotePause) {
        g_currentPauseMode.store(mode, std::memory_order_release);
        g_origSetPause(ecx, mode);
        return;
    }

    const uint64_t nowMs = GetTickCount64();
    const bool isHost = MpSession::IsHost();
    const std::string actor = MpSession::GetLocalPlayerName();

    const swmp::PauseDecision decision =
        g_pauseController.RequestLocalSetMode(nowMs, mode, actor, isHost);

    if (!decision.accepted) {
        return;
    }

    g_currentPauseMode.store(decision.targetMode, std::memory_order_release);
    g_origSetPause(ecx, decision.targetMode);

    if (decision.shouldSendPacket) {
        MpSession::OnLocalPauseChanged(decision.targetMode);
    }
}
```

If Spacebar is intercepted directly in a custom input handler instead of relying solely on the game's `SetPause(mode)` call, invoke `RequestLocalTogglePause` so resuming restores the previous `1x`/`2x`/`4x` speed:

```cpp
const swmp::PauseDecision decision =
    g_pauseController.RequestLocalTogglePause(GetTickCount64(), localName, isHost);
if (decision.accepted) {
    MpHooks::ApplyRemotePause(decision.targetMode);
    if (decision.shouldSendPacket) {
        MpSession::OnLocalPauseChanged(decision.targetMode);
    }
}
```

## Wiring `MsgSetPause` in `MpSession`

When receiving `MsgType::SetPause` (`src/net/Protocol.h`, `MsgSetPause { hdr, mode, sender[32] }`):

```cpp
case MsgType::SetPause:
    if (payload.size() >= sizeof(MsgSetPause)) {
        MsgSetPause msg{};
        std::memcpy(&msg, payload.data(), sizeof(msg));
        msg.sender[sizeof(msg.sender) - 1] = '\0';

        const bool isLocalHost = g_transport && g_transport->IsHost();
        const bool remoteIsHost = !isLocalHost;
        const std::string sender = msg.sender[0] ? msg.sender : "";

        const swmp::PauseDecision decision = g_pauseController.ApplyRemoteSetPause(
            GetTickCount64(), msg.mode, sender, remoteIsHost, isLocalHost);

        if (decision.accepted) {
            g_lastPauseBy = g_pauseController.GetLastActorName();
            g_lastKnownPauseMode = decision.targetMode;
            g_pendingGamePauseMode = decision.targetMode;
            g_hasPendingGamePause = true;
            if (isLocalHost) {
                BroadcastSetPause(decision.targetMode, g_lastPauseBy, peerId);
            }
        } else if (decision.shouldBroadcastAuthoritative && isLocalHost) {
            BroadcastSetPause(decision.targetMode, g_pauseController.GetLastActorName(), 0);
        }
    }
    break;
```

Notes:
- Host always wins colliding toggles within the 500 ms cooldown window.
- When Host rejects a colliding Client toggle inside cooldown, `shouldBroadcastAuthoritative` is `true`, so Host broadcasts its current authoritative mode and actor name to `excludePeerId = 0`.
- Client always accepts Host overrides even inside its own 500 ms cooldown window.
- In a 2-player Host/Client session, `remoteIsHost == !isLocalHost`. For future >2-player lobbies, derive `remoteIsHost` from `peerId == hostPeerId`.

## Rendering the Attribution Banner in the HUD Overlay

Poll `GetBannerText(GetTickCount64())` once per frame from the in-game overlay / lobby status HUD:

```cpp
const std::string banner = g_pauseController.GetBannerText(GetTickCount64());
if (!banner.empty()) {
    // Draw e.g. "PAUSED by Ace", "RESUMED (1x) by Viper", "SPEED 2x by Ace", "SPEED 4x by Viper"
    DrawHudBannerCenteredTop(banner);
}
```

The banner automatically clears once `kPauseBannerDurationMs` (3000 ms) has elapsed.

For UI feedback on blocked Spacebar presses, `IsCooldownActive(nowMs)` and `GetCooldownRemainingMs(nowMs)` can optionally drive a subtle cooldown indicator or log entry.

## Post-Merge Checklist

1. Guard `g_pauseController` if called from both the ENet receive thread and `GameApp::MainTick` (the game thread).
2. Remove redundant `g_lastPauseBy` / `g_lastKnownPauseMode` duplication once `MpSession` snapshot reads directly from `g_pauseController`.
3. Keep `MsgSetPause` wire layout backwards-compatible (or bump `kProtocolVersion` if adding `seq` on the wire in a follow-up).
4. Verify with two live instances pressing Spacebar simultaneously: both settle on Host's mode within one RTT and show the Host's attribution banner.
