#include "game/FleetEditor.h"
#include "game/LobbyProfile.h"

#include <Windows.h>

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace swmp;

namespace {

std::string TempIniPath() {
    char directory[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, directory);
    return std::string(directory) + "sw_mp_test_" + std::to_string(GetCurrentProcessId()) + ".ini";
}

void ProfileSurvivesRoundTrip() {
    const std::string path = TempIniPath();
    DeleteFileA(path.c_str());

    LobbyProfile missing;
    assert(!LoadLobbyProfile(path, missing));

    LobbyProfile saved;
    saved.playerName = "Wilk";
    saved.targetIp = "10.0.0.7";
    saved.port = 27100;
    saved.budgetCredits = 600000;
    saved.mode = ArenaPreset::DuelCustomHangar;
    saved.hasCustomFleet = true;
    saved.fleet = MakeStarterFleet(600000, true);
    fleet::StepRow(saved.fleet, 2, {fleet::Field::Skin, 0}, 1);
    assert(SaveLobbyProfile(path, saved));

    LobbyProfile loaded;
    assert(LoadLobbyProfile(path, loaded));
    assert(loaded.playerName == saved.playerName);
    assert(loaded.targetIp == saved.targetIp);
    assert(loaded.port == saved.port);
    assert(loaded.budgetCredits == saved.budgetCredits);
    assert(loaded.mode == saved.mode);
    assert(loaded.hasCustomFleet);
    assert(std::memcmp(&loaded.fleet, &saved.fleet, sizeof(saved.fleet)) == 0);

    saved.hasCustomFleet = false;
    assert(SaveLobbyProfile(path, saved));
    LobbyProfile starter;
    assert(LoadLobbyProfile(path, starter));
    assert(!starter.hasCustomFleet);
    DeleteFileA(path.c_str());
}

void InvalidValuesKeepDefaults() {
    const std::string path = TempIniPath();
    DeleteFileA(path.c_str());
    WritePrivateProfileStringA("Profile", "Port", "99", path.c_str());
    WritePrivateProfileStringA("Profile", "BudgetCredits", "5", path.c_str());
    WritePrivateProfileStringA("Profile", "FleetSaved", "1", path.c_str());
    WritePrivateProfileStringA("Fleet", "Base", "1,2,300", path.c_str());
    LobbyProfile profile;
    assert(LoadLobbyProfile(path, profile));
    assert(profile.port == 27015);
    assert(profile.budgetCredits == kDefaultBudgetCredits);
    assert(!profile.hasCustomFleet);
    DeleteFileA(path.c_str());
}

void EveryUnitFitsTheEditor() {
    size_t hulls = 0;
    size_t pilots = 0;
    GetHullCatalog(hulls);
    GetFighterPilotCatalog(pilots);
    PlayerFleetConfig fleet = MakeStarterFleet(kDefaultBudgetCredits);
    for (size_t hull = 0; hull < hulls; ++hull) {
        for (size_t pilot = 0; pilot < pilots; ++pilot) {
            fleet.pilots[0].hullIdx = static_cast<uint8_t>(hull);
            fleet.pilots[0].pilotIdx = static_cast<uint8_t>(pilot);
            assert(fleet::RowsForUnit(fleet, 1).size() <= fleet::kMaxRows);
        }
    }
    size_t commanders = 0;
    GetBasePilotCatalog(commanders);
    for (size_t commander = 0; commander < commanders; ++commander) {
        fleet.base.pilotIdx = static_cast<uint8_t>(commander);
        assert(fleet::RowsForUnit(fleet, fleet::kBaseUnit).size() <= fleet::kMaxRows);
    }
}

void SteppingWrapsAndComesBack() {
    const PlayerFleetConfig original = MakeStarterFleet(kDefaultBudgetCredits);
    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) {
        for (const fleet::Row row : fleet::RowsForUnit(original, unit)) {
            if (row.field == fleet::Field::Hull) continue;
            PlayerFleetConfig fleet = original;
            const size_t start = fleet::ReadRow(fleet, unit, row).index;
            fleet::StepRow(fleet, unit, row, 1);
            fleet::StepRow(fleet, unit, row, -1);
            assert(fleet::ReadRow(fleet, unit, row).index == start);
            size_t steps = 0;
            do {
                fleet::StepRow(fleet, unit, row, -1);
                ++steps;
            } while (fleet::ReadRow(fleet, unit, row).index != start && steps < 100);
            assert(steps < 100);
        }
    }
}

void UnitActionsRespectBudget() {
    PlayerFleetConfig fleet = MakeStarterFleet(kDefaultBudgetCredits);
    fleet::ToggleUnit(fleet, 3);
    assert(!fleet::IsUnitActive(fleet, 3));
    assert(fleet::RowsForUnit(fleet, 3).empty());
    assert(fleet::UnitCost(fleet, 3) == 0);
    fleet::ToggleUnit(fleet, fleet::kBaseUnit);
    assert(fleet::IsUnitActive(fleet, fleet::kBaseUnit));

    fleet::StripUnit(fleet, 1);
    assert(ComputePilotModulesCost(fleet.pilots[0]) == 0);
    fleet::AutoEquipUnit(fleet, 1, kDefaultBudgetCredits);
    assert(ComputePilotModulesCost(fleet.pilots[0]) > 0);
    assert(ComputeFleetCost(fleet) <= kDefaultBudgetCredits);
}

}

int main() {
    ProfileSurvivesRoundTrip();
    InvalidValuesKeepDefaults();
    EveryUnitFitsTheEditor();
    SteppingWrapsAndComesBack();
    UnitActionsRespectBudget();
    std::printf("[PASS] test_lobby_model: all assertions passed\n");
    return 0;
}
