#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

/// One stack of modules, missiles, or unmounted ship hulls in cargo/port storage.
struct FleetInventoryItem {
    std::string name;
    int32_t count = 1;
    bool isShip = false;
};

/// Persistent state of a single pilot and their assigned ship loadout.
struct FleetPilotProfile {
    std::string pilotId;
    std::string shipHull;
    bool isMothershipPilot = false;
    bool docked = false;
    bool dead = false;
    float experience = 0.0f;
    std::vector<std::string> mountedModules;
    std::vector<std::string> passivePerks;
    std::vector<std::string> activePerks;
};

/// Persistent snapshot of one player's fleet (Mothership, pilots, XP, perks, cargo, credits).
struct FleetProfile {
    uint32_t schemaVersion = 1;
    uint32_t revision = 1;
    int32_t credits = 0;
    std::string mothershipHull;
    std::vector<std::string> mothershipModules;
    std::vector<FleetInventoryItem> mothershipCargo;
    std::vector<FleetInventoryItem> portStorage;
    std::vector<FleetPilotProfile> pilots;
};

/// Serializes a FleetProfile into a human-readable INI/text document.
std::string SerializeFleetProfile(const FleetProfile& profile);

/// Parses a serialized FleetProfile text document. Returns false if schema/format is invalid.
bool DeserializeFleetProfile(const std::string& text, FleetProfile& outProfile);

/// Writes a serialized FleetProfile to a UTF-16 path (atomic best-effort overwrite).
bool SaveFleetProfileToFile(const std::wstring& path, const FleetProfile& profile);

/// Reads and parses a FleetProfile from a UTF-16 path.
bool LoadFleetProfileFromFile(const std::wstring& path, FleetProfile& outProfile);

} // namespace swmp
