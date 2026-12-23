#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp::EscapePodHooks {

struct DriftingPodInfo {
    uint8_t ownerTeam = 1;
    std::string pilotId;
};

std::vector<DriftingPodInfo> GetActiveDriftingPods();

/// Installs MinHook detours for IRescuePod::SetPilot, Inventory::AddRescuePod,
/// and RescuePodModule::OnDestruction.
bool Install();

/// Removes installed escape pod hooks and clears tracked state.
void Shutdown();

/// Clears per-match tracked pods (on arena launch / disconnect / reset).
void ResetState();

/// Per-frame tick on StarWolves.exe main thread:
/// resolves pod containers, announces Host pods over net, handles partner Mothership
/// proximity pickup, and drives SW_MP_SPIKE2_TEST=1 E2E verification.
void Tick();

/// Called from Hook_CarcassApplyDamage before damage is applied.
/// Returns true to block damage (during Host/SP 30s grace period or on Client proxies),
/// and flags combatKilled when lethal damage strikes past the grace period.
bool ShouldBlockCarcassDamage(void* carcass, float dmg);

/// Returns true if modulePtr's vtable matches RescuePodModule (0x00667278),
/// so salvage Loot sync skips rescue pods.
bool IsRescuePodModule(const void* modulePtr);

/// Returns true while spawning a Client proxy pod via CreateFloatingModule("rescuePod").
bool IsSpawningClientProxy();

/// Overrides the pod protection grace window (default 30000 ms).
void SetGracePeriodMs(uint32_t graceMs);
uint32_t GetGracePeriodMs();

/// Overrides the FleetProfile path updated immediately on pilot permadeath.
void SetPermadeathProfilePath(const std::wstring& path);
std::wstring GetPermadeathProfilePath();

/// Optional callback fired immediately on combat RescuePod destruction (ownerTeam: 1=P1, 2=P2).
using PermadeathCallback = void(*)(uint8_t ownerTeam, const char* pilotId);
void SetPermadeathCallback(PermadeathCallback cb);

/// Network sync entrypoints invoked on the game main thread by MpSession.
void SpawnClientProxyPod(uint32_t podNetId, uint8_t ownerTeam, const char* pilotId, const float pos[3]);
void HandleHostRemotePickup(uint32_t podNetId, uint32_t collectorNetId);
void OnClientRemotePodPickedUp(uint32_t podNetId, uint32_t collectorNetId, const char* pilotId);
void OnClientRemotePodDestroyed(uint32_t podNetId, const char* pilotId);

} // namespace swmp::EscapePodHooks
