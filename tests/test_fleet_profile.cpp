#include "../src/game/FleetProfile.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

static swmp::FleetProfile MakeSampleProfile() {
    swmp::FleetProfile fp;
    fp.schemaVersion = 1;
    fp.revision = 42;
    fp.credits = 185400;
    fp.mothershipHull = "Mship_player";
    fp.mothershipModules = {"Berdiche", "Berdiche", "Radar_L3", "ShieldGen_3"};
    fp.mothershipCargo = {
        {"GK_15", 4, false},
        {"M_Harpoon_1", 12, false},
        {"Fighter_Tiger", 1, true},
    };
    fp.portStorage = {
        {"Laser_H2", 2, false},
        {"Excalibur", 1, true},
    };

    swmp::FleetPilotProfile p0;
    p0.pilotId = "Hero";
    p0.shipHull = "Mship_player";
    p0.isMothershipPilot = true;
    p0.docked = false;
    p0.dead = false;
    p0.experience = 432.5f;
    p0.passivePerks = {"Hero_pil_perk", "Trader"};
    p0.activePerks = {"MaxSpeedBoost", "ShieldOverload"};

    swmp::FleetPilotProfile p1;
    p1.pilotId = "Ace";
    p1.shipHull = "Excalibur";
    p1.isMothershipPilot = false;
    p1.docked = true;
    p1.dead = false;
    p1.experience = 1280.25f;
    p1.mountedModules = {"GK_20", "GK_20", "M_Stinger", "Booster_2"};
    p1.passivePerks = {"Ace_gun_perk", "DeadEye"};
    p1.activePerks = {"PrecisionShot"};

    swmp::FleetPilotProfile p2;
    p2.pilotId = "Corsair";
    p2.shipHull = "Tiger";
    p2.isMothershipPilot = false;
    p2.docked = false;
    p2.dead = true;
    p2.experience = 90.0f;

    fp.pilots = {p0, p1, p2};
    return fp;
}

int main() {
    const swmp::FleetProfile original = MakeSampleProfile();
    const std::string text = swmp::SerializeFleetProfile(original);

    swmp::FleetProfile parsed{};
    assert(swmp::DeserializeFleetProfile(text, parsed));
    assert(parsed.schemaVersion == original.schemaVersion);
    assert(parsed.revision == original.revision);
    assert(parsed.credits == original.credits);
    assert(parsed.mothershipHull == original.mothershipHull);
    assert(parsed.mothershipModules == original.mothershipModules);
    assert(parsed.mothershipCargo.size() == 3);
    assert(parsed.mothershipCargo[0].name == "GK_15" && parsed.mothershipCargo[0].count == 4 && !parsed.mothershipCargo[0].isShip);
    assert(parsed.mothershipCargo[2].name == "Fighter_Tiger" && parsed.mothershipCargo[2].isShip);
    assert(parsed.portStorage.size() == 2);
    assert(parsed.portStorage[1].name == "Excalibur" && parsed.portStorage[1].isShip);

    assert(parsed.pilots.size() == 3);
    assert(parsed.pilots[0].pilotId == "Hero" && parsed.pilots[0].isMothershipPilot);
    assert(std::fabs(parsed.pilots[0].experience - 432.5f) < 0.01f);
    assert(parsed.pilots[0].passivePerks == original.pilots[0].passivePerks);
    assert(parsed.pilots[0].activePerks == original.pilots[0].activePerks);

    assert(parsed.pilots[1].pilotId == "Ace" && parsed.pilots[1].docked && !parsed.pilots[1].dead);
    assert(parsed.pilots[1].mountedModules == original.pilots[1].mountedModules);
    assert(parsed.pilots[2].pilotId == "Corsair" && parsed.pilots[2].dead);

    // Verify file save/load round-trip
    const std::wstring tmpPath = L"test_fleet_profile_tmp.ini";
    assert(swmp::SaveFleetProfileToFile(tmpPath, original));
    swmp::FleetProfile fromFile{};
    assert(swmp::LoadFleetProfileFromFile(tmpPath, fromFile));
    assert(fromFile.credits == original.credits);
    assert(fromFile.pilots.size() == 3);
    _wremove(tmpPath.c_str());

    // Reject missing metadata header
    swmp::FleetProfile bad{};
    assert(!swmp::DeserializeFleetProfile("credits=100\n", bad));

    std::printf("[PASS] test_fleet_profile: all assertions passed (%zu bytes serialized)\n", text.size());
    return 0;
}
