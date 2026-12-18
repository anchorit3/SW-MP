#pragma once

#include "../game/FleetProfile.h"
#include <string>

namespace swmp::FleetTransfer {

/// Exports the local player's live fleet (Mothership, pilots, XP, perks, modules, cargo, credits).
bool ExportLocalPlayerFleet(FleetProfile& outProfile);

/// Imports a saved FleetProfile onto the live local player's fleet on the current map.
bool ImportLocalPlayerFleet(const FleetProfile& profile);

/// Returns <sw_mp.dll dir>\spike1_fleet.profile without any hardcoded user paths.
std::wstring GetDefaultSpikeProfilePath();

/// Polls edge-triggered Spike 1 test hotkeys:
///   Ctrl+F9  -> Export live fleet to spike1_fleet.profile
///   Ctrl+F10 -> Import spike1_fleet.profile onto the active map
void TickSpike1Hotkeys();

} // namespace swmp::FleetTransfer
