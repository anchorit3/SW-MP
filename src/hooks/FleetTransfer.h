#pragma once

#include "../game/FleetProfile.h"
#include <string>

namespace swmp::FleetTransfer {

/// Exports the local player's live fleet (Mothership, pilots, XP, perks, modules, cargo, credits).
bool ExportLocalPlayerFleet(FleetProfile& outProfile);

/// Exports live fleet belonging to sideName ("Player" or "MP_Ally_Team").
/// For "Player", delegates to ExportLocalPlayerFleet.
bool ExportSideFleet(const char* sideName, void* mothershipOverride, FleetProfile& outProfile);

/// Applies modules, passive perks, active perks, and XP (last) onto a live pilot+ship.
bool ApplyPilotProfileToLiveShip(void* pilot, void* ship, const FleetPilotProfile& profile);

bool ApplyModulesToLiveShip(void* ship, const std::vector<std::string>& modules);

/// Reads live XP, passive perks, and active special perks from a live Pilot*.
bool ReadLivePilotState(void* pilot, float& outXp,
                        std::vector<std::string>& outPassive,
                        std::vector<std::string>& outActive);

bool ReadShipPilotProgress(void* ship, float& outXp,
                           std::vector<std::string>& outPassivePerks,
                           std::vector<std::string>& outActivePerks);
bool ReadShipHullAndPilot(void* ship, std::string& outHull, std::string& outPilotId);
bool ApplyShipPilotXp(void* ship, float xp);
bool GrantShipPilotPerk(void* ship, const char* perkName, bool isActive);
bool LearnShipPilotPerk(void* ship, const char* perkName);
bool UnlearnShipPilotPerk(void* ship, const char* perkName, int32_t refundOverride);

/// Registers/clears XML carcass template names for runtime "MP_*" instance tags.
void RegisterRuntimeHullTemplate(const char* runtimeName, const char* xmlHull);
void ClearRuntimeHullTemplates();

/// Imports a saved FleetProfile onto the live local player's fleet on the current map.
bool ImportLocalPlayerFleet(const FleetProfile& profile);

/// Returns <sw_mp.dll dir>\spike1_fleet.profile without any hardcoded user paths.
std::wstring GetDefaultSpikeProfilePath();

/// Polls edge-triggered Spike 1 test hotkeys:
///   Ctrl+F9  -> Export live fleet to spike1_fleet.profile
///   Ctrl+F10 -> Import spike1_fleet.profile onto the active map
void TickSpike1Hotkeys();

} // namespace swmp::FleetTransfer
