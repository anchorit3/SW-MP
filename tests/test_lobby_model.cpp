#include "game/FleetEditor.h"
#include "game/ItemArt.h"
#include "game/LobbyProfile.h"

#include <Windows.h>

#include <algorithm>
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

size_t CountSlots(const art::ShipSheet& sheet, fleet::Field field) {
    return std::count_if(sheet.slots, sheet.slots + sheet.slotCount,
                         [field](const art::SlotPlace& slot) { return slot.field == field; });
}

void EveryHullHasASheetWithAllItsSlots() {
    size_t count = 0;
    const HullSpec* hulls = GetHullCatalog(count);
    for (size_t i = 0; i < count; ++i) {
        const art::ShipSheet* sheet = art::FindShipSheet(hulls[i].xmlName);
        assert(sheet);
        assert(CountSlots(*sheet, fleet::Field::BigGun) == hulls[i].bigGuns);
        assert(CountSlots(*sheet, fleet::Field::SmallGun) == hulls[i].smallGuns);
        assert(CountSlots(*sheet, fleet::Field::Rocket) == hulls[i].rockets);
        assert(CountSlots(*sheet, fleet::Field::System) == hulls[i].systems);
        size_t skins = 0;
        const HullSkinSpec* skin = GetHullSkins(static_cast<uint8_t>(i), skins);
        for (size_t s = 0; s < skins; ++s) assert(!art::HullImage(skin[s].xmlName).empty());
    }
    const art::ShipSheet* base = art::FindShipSheet("Mothership");
    assert(base);
    assert(CountSlots(*base, fleet::Field::Turret) == kMaxBaseTurrets);
    assert(CountSlots(*base, fleet::Field::BaseSystem) == kMaxBaseSystems);
    assert(art::BaseImage("Mothership") == "mothership_icon");
    assert(art::BaseImage("Mothership_tri") == "MP_Mship_Tri");
}

void EveryShopItemHasAnImageAndCanBeBought() {
    const PlayerFleetConfig original = MakeStarterFleet(kMaxBudgetCredits);
    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) {
        for (const fleet::ShopItem& item : fleet::ShopItems(original, unit, fleet::Category::All)) {
            if (fleet::IsModuleField(item.field)) assert(!art::ModuleImage(item.value.xmlName).empty());
            PlayerFleetConfig fleet = original;
            fleet::Purchase(fleet, unit, item, fleet::kNoSlot);
            assert(ComputeFleetCost(fleet) == fleet::CostAfterPurchase(original, unit, item, fleet::kNoSlot));
            bool owned = false;
            for (const fleet::Row row : fleet::RowsForUnit(fleet, unit)) {
                owned |= row.field == item.field && fleet::ReadRow(fleet, unit, row).index == item.value.index;
            }
            assert(owned);
        }
    }
}

void PurchasePrefersTheChosenSlotThenAFreeOne() {
    PlayerFleetConfig fleet = MakeStarterFleet(kDefaultBudgetCredits);
    fleet::StripUnit(fleet, fleet::kBaseUnit);
    const auto turrets = fleet::ShopItems(fleet, fleet::kBaseUnit, fleet::Category::Guns);
    assert(!turrets.empty());
    fleet::Purchase(fleet, fleet::kBaseUnit, turrets[0], 2);
    assert(fleet.base.turrets[2] == turrets[0].value.index);
    fleet::Purchase(fleet, fleet::kBaseUnit, turrets[1], fleet::kNoSlot);
    assert(fleet.base.turrets[0] == turrets[1].value.index);
    fleet::Assign(fleet, fleet::kBaseUnit, {fleet::Field::Turret, 0}, 0);
    assert(fleet.base.turrets[0] == 0);

    fleet::ToggleUnit(fleet, 4);
    const auto hulls = fleet::ShopItems(fleet, 4, fleet::Category::All);
    assert(!hulls.empty() && hulls[0].field == fleet::Field::Hull);
    fleet::Purchase(fleet, 4, hulls[3], fleet::kNoSlot);
    assert(fleet::IsUnitActive(fleet, 4));
    assert(fleet.pilots[3].hullIdx == 3);
}

}

int main() {
    EveryHullHasASheetWithAllItsSlots();
    EveryShopItemHasAnImageAndCanBeBought();
    PurchasePrefersTheChosenSlotThenAFreeOne();
    ProfileSurvivesRoundTrip();
    InvalidValuesKeepDefaults();
    EveryUnitFitsTheEditor();
    SteppingWrapsAndComesBack();
    UnitActionsRespectBudget();
    std::printf("[PASS] test_lobby_model: all assertions passed\n");
    return 0;
}
