#include "game/FleetEditor.h"
#include "game/ItemArt.h"
#include "game/LobbyProfile.h"
#include "net/ChatFormat.h"
#include "net/LocalAddress.h"
#include "net/Protocol.h"
#include "net/ShipInterpolator.h"
#include "net/ShopSync.h"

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
    saved.holdings.fleet = MakeStarterFleet(600000, true);
    assert(fleet::AddToStock(saved.holdings.stock, fleet::Field::BigGun, 3, 12));
    assert(fleet::AddToStock(saved.holdings.stock, fleet::Field::Hull, 0));
    saved.holdings.saleLosses = 1250;
    fleet::StepRow(saved.holdings.fleet, 2, {fleet::Field::Skin, 0}, 1);
    assert(SaveLobbyProfile(path, saved));

    LobbyProfile loaded;
    assert(LoadLobbyProfile(path, loaded));
    assert(loaded.playerName == saved.playerName);
    assert(loaded.targetIp == saved.targetIp);
    assert(loaded.port == saved.port);
    assert(loaded.budgetCredits == saved.budgetCredits);
    assert(loaded.mode == saved.mode);
    assert(loaded.hasCustomFleet);
    assert(std::memcmp(&loaded.holdings.fleet, &saved.holdings.fleet, sizeof(PlayerFleetConfig)) == 0);
    assert(loaded.holdings.saleLosses == 1250);
    assert(loaded.holdings.stock.size() == 2);
    assert(loaded.holdings.stock[0].field == fleet::Field::Hull);
    assert(fleet::CountInStock(loaded.holdings.stock, fleet::Field::BigGun, 3) == 12);

    saved.hasCustomFleet = false;
    saved.mode = ArenaPreset::CoopCampaign;
    assert(SaveLobbyProfile(path, saved));
    LobbyProfile starter;
    assert(LoadLobbyProfile(path, starter));
    assert(!starter.hasCustomFleet);
    assert(starter.mode == ArenaPreset::CoopCampaign);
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
    fleet::Holdings holdings{MakeStarterFleet(kDefaultBudgetCredits), {}};
    const uint32_t before = fleet::TotalCost(holdings);
    const uint32_t pilotCost = GetFighterPilotSpecSafe(holdings.fleet.pilots[2].pilotIdx).cost;
    fleet::ToggleUnit(holdings, 3);
    assert(!fleet::IsUnitActive(holdings.fleet, 3));
    assert(fleet::RowsForUnit(holdings.fleet, 3).empty());
    assert(fleet::UnitCost(holdings.fleet, 3) == 0);
    assert(fleet::TotalCost(holdings) == before - pilotCost);
    fleet::ToggleUnit(holdings, 3);
    assert(fleet::IsUnitActive(holdings.fleet, 3));
    assert(fleet::TotalCost(holdings) == before);
    fleet::ToggleUnit(holdings, fleet::kBaseUnit);
    assert(fleet::IsUnitActive(holdings.fleet, fleet::kBaseUnit));

    fleet::StripUnit(holdings, 1);
    assert(ComputePilotModulesCost(holdings.fleet.pilots[0]) == 0);
    assert(fleet::TotalCost(holdings) == before);
    fleet::AutoEquipUnit(holdings, 1, kDefaultBudgetCredits);
    assert(fleet::TotalCost(holdings) <= kDefaultBudgetCredits);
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

void EveryShopItemHasAnImageAndStacksInTheStock() {
    fleet::Stock stock;
    uint32_t cost = 0;
    const auto items = fleet::ShopItems(fleet::Category::All);
    for (const fleet::ShopItem& item : items) {
        assert(!(fleet::IsModuleField(item.field) ? art::ModuleImage(item.value.xmlName) : art::HullImage(item.value.xmlName)).empty());
        for (int copy = 0; copy < 20; ++copy) assert(fleet::AddToStock(stock, item.field, item.value.index));
        cost += 20 * item.value.cost;
        assert(fleet::CountInStock(stock, item.field, item.value.index) == 20);
    }
    assert(stock.size() == items.size());
    assert(fleet::StockCost(stock) == cost);
    for (size_t i = 0; i < items.size(); ++i) assert(stock[i].field == items[i].field && stock[i].index == items[i].value.index);
    assert(!fleet::AddToStock(stock, fleet::Field::BigGun, 0));
    assert(!fleet::AddToStock(stock, fleet::Field::Pilot, 1));
    assert(!fleet::AddToStock(stock, fleet::Field::Hull, 0, fleet::kMaxStackCount));
}

void SwappedModulesReturnToTheStock() {
    fleet::Holdings holdings{MakeStarterFleet(kDefaultBudgetCredits), {}};
    fleet::StripUnit(holdings, fleet::kBaseUnit);
    holdings.stock.clear();
    const fleet::Row slot{fleet::Field::Turret, 2};
    assert(!fleet::MountFromStock(holdings, fleet::kBaseUnit, slot, 1));
    fleet::AddToStock(holdings.stock, fleet::Field::Turret, 1);
    fleet::AddToStock(holdings.stock, fleet::Field::Turret, 2);
    const uint32_t cost = fleet::TotalCost(holdings);
    assert(fleet::MountFromStock(holdings, fleet::kBaseUnit, slot, 1));
    assert(fleet::MountFromStock(holdings, fleet::kBaseUnit, slot, 2));
    assert(holdings.fleet.base.turrets[2] == 2);
    assert(fleet::CountInStock(holdings.stock, fleet::Field::Turret, 1) == 1);
    assert(fleet::CountInStock(holdings.stock, fleet::Field::Turret, 2) == 0);
    fleet::Unmount(holdings, fleet::kBaseUnit, slot);
    assert(holdings.fleet.base.turrets[2] == 0);
    assert(fleet::CountInStock(holdings.stock, fleet::Field::Turret, 2) == 1);
    assert(fleet::TotalCost(holdings) == cost);
    assert(!fleet::MountFromStock(holdings, 1, slot, 2));
}

void ModulesFindASuitableSlot() {
    fleet::Holdings holdings{MakeStarterFleet(kDefaultBudgetCredits), {}};
    fleet::StripUnit(holdings, fleet::kBaseUnit);
    holdings.stock.clear();
    fleet::AddToStock(holdings.stock, fleet::Field::Turret, 1, 4);
    fleet::AddToStock(holdings.stock, fleet::Field::Turret, 2);
    fleet::AddToStock(holdings.stock, fleet::Field::Hull, 1);
    for (int turret = 0; turret < 4; ++turret) assert(fleet::FitFromStock(holdings, fleet::kBaseUnit, fleet::Field::Turret, 1));
    for (const uint8_t turret : holdings.fleet.base.turrets) assert(turret == 1);
    assert(fleet::FitFromStock(holdings, fleet::kBaseUnit, fleet::Field::Turret, 2));
    assert(holdings.fleet.base.turrets[0] == 2);
    assert(fleet::CountInStock(holdings.stock, fleet::Field::Turret, 1) == 1);
    assert(!fleet::FitFromStock(holdings, 1, fleet::Field::Turret, 1));
    assert(fleet::CountInStock(holdings.stock, fleet::Field::Turret, 1) == 1);
    assert(!fleet::FitFromStock(holdings, fleet::kBaseUnit, fleet::Field::Hull, 1));
    assert(fleet::FitFromStock(holdings, 2, fleet::Field::Hull, 1));

    const uint32_t cost = fleet::TotalCost(holdings);
    assert(fleet::SwapSlots(holdings.fleet, fleet::kBaseUnit, {fleet::Field::Turret, 0}, fleet::kBaseUnit, {fleet::Field::Turret, 3}));
    assert(holdings.fleet.base.turrets[0] == 1 && holdings.fleet.base.turrets[3] == 2);
    assert(fleet::TotalCost(holdings) == cost);
    assert(!fleet::SwapSlots(holdings.fleet, fleet::kBaseUnit, {fleet::Field::Turret, 0}, 1, {fleet::Field::Turret, 0}));
    assert(!fleet::SwapSlots(holdings.fleet, fleet::kBaseUnit, {fleet::Field::Turret, 0}, fleet::kBaseUnit, {fleet::Field::BaseSystem, 0}));
}

void SwappedShipsLoseNothing() {
    size_t hulls = 0;
    GetHullCatalog(hulls);
    for (size_t hull = 0; hull < hulls; ++hull) {
        fleet::Holdings holdings{MakeStarterFleet(kMaxBudgetCredits), {}};
        const uint8_t oldHull = holdings.fleet.pilots[0].hullIdx;
        fleet::AddToStock(holdings.stock, fleet::Field::Hull, hull);
        const uint32_t cost = fleet::TotalCost(holdings);
        assert(fleet::PlaceHullFromStock(holdings, 1, hull));
        assert(holdings.fleet.pilots[0].hullIdx == hull);
        assert(fleet::CountInStock(holdings.stock, fleet::Field::Hull, oldHull) == 1);
        assert(fleet::TotalCost(holdings) == cost);

        fleet::ToggleUnit(holdings, 4);
        fleet::AddToStock(holdings.stock, fleet::Field::Hull, hull);
        assert(fleet::PlaceHullFromStock(holdings, 4, hull));
        assert(fleet::IsUnitActive(holdings.fleet, 4));
        assert(ComputePilotModulesCost(holdings.fleet.pilots[3]) == 0);
    }
}

void SellingGivesHalfBack() {
    assert(fleet::SalePrice(0) == 0 && fleet::SalePrice(1) == 1 && fleet::SalePrice(5) == 2 && fleet::SalePrice(100) == 50);
    fleet::Holdings holdings{MakeStarterFleet(kDefaultBudgetCredits), {}};
    const uint32_t before = fleet::TotalCost(holdings);
    const uint32_t price = fleet::DescribeItem(fleet::Field::Hull, 5).cost;
    assert(!fleet::SellFromStock(holdings, fleet::Field::Hull, 5));
    fleet::AddToStock(holdings.stock, fleet::Field::Hull, 5);
    assert(fleet::TotalCost(holdings) == before + price);
    assert(fleet::SellFromStock(holdings, fleet::Field::Hull, 5));
    assert(fleet::TotalCost(holdings) == before + price - fleet::SalePrice(price));
}

void AutoEquipSellsWhatItReplaces() {
    for (size_t unit = 0; unit < fleet::kUnitCount; ++unit) {
        fleet::Holdings holdings{MakeStarterFleet(kDefaultBudgetCredits), {}};
        const uint32_t budget = kDefaultBudgetCredits * 3;
        const uint32_t before = fleet::UnitCost(holdings.fleet, unit);
        fleet::AutoEquipUnit(holdings, unit, budget);
        assert(fleet::UnitCost(holdings.fleet, unit) >= before);
        assert(fleet::TotalCost(holdings) <= budget);
        for (int press = 0; press < 5; ++press) {
            const uint32_t cost = fleet::UnitCost(holdings.fleet, unit);
            fleet::AutoEquipUnit(holdings, unit, budget);
            assert(fleet::UnitCost(holdings.fleet, unit) >= cost);
            assert(fleet::TotalCost(holdings) <= budget);
        }
    }
}

void SquadPaintCoversTheWholeTeam() {
    PlayerFleetConfig fleet = MakeStarterFleet(kDefaultBudgetCredits);
    for (size_t step = 0; step < kMaxBaseVariants; ++step) {
        fleet::StepSquadPaint(fleet, 1);
        assert(fleet::SquadPaint(fleet) == fleet.base.hullVariant);
    }
    fleet::StepSquadPaint(fleet, 2);
    const uint8_t painted = fleet.pilots[0].skinIdx;
    fleet::StepRow(fleet, 1, {fleet::Field::Skin, 0}, 1);
    assert(fleet.pilots[0].skinIdx != painted);
    assert(fleet::SquadPaint(fleet) == fleet::kNoSlot);
}

void OnlyUsefulAddressesAreShown() {
    const std::vector<std::string> all = {"192.168.230.1", "172.17.224.1", "127.0.0.1", "192.168.1.63", "100.101.5.6", "25.3.4.5", "26.10.20.30"};
    const std::vector<std::string> expected = {"192.168.1.63", "100.101.5.6", "25.3.4.5", "26.10.20.30"};
    assert(PickShareableAddresses("192.168.1.63", all) == expected);
    assert((PickShareableAddresses("", {"127.0.0.1", "10.0.0.2"}) == std::vector<std::string>{"10.0.0.2"}));
    assert(PickShareableAddresses("", {}).empty());
    assert(!IsVpnAddress("100.63.0.1"));
    assert(IsVpnAddress("26.10.20.30"));
    assert(!IsVpnAddress("27.0.0.1"));
}

void ProtocolPortalAndPatrolLayout() {
    assert(kProtocolVersion == 27);
    assert(static_cast<uint8_t>(ArenaPreset::CoopCampaign) == 7);
    assert(IsCoopPreset(ArenaPreset::CoopCampaign));
    assert(IsCampaignPreset(ArenaPreset::CoopCampaign));
    assert(!IsCampaignPreset(ArenaPreset::CoopCustomHangar));
    assert(static_cast<uint8_t>(OrderType::ComeToPortal) == 8);
    assert(static_cast<uint8_t>(MsgType::RoundPatrolOrder) == 33);
    assert(static_cast<uint8_t>(MsgType::ShipStanceSync) == 34);
    assert(static_cast<uint8_t>(MsgType::ShipCombatHudSync) == 35);
    assert(static_cast<uint8_t>(MsgType::PilotXpSync) == 36);
    assert(static_cast<uint8_t>(MsgType::PilotPerkSync) == 37);
    assert(static_cast<uint8_t>(StanceKind::WingRole) == 1);
    assert(static_cast<uint8_t>(StanceKind::WeaponToggle) == 2);
    assert(kMaxPatrolWaypoints == 16);
    assert(kMaxSyncedRocketSlots == 6);
    assert(kMaxSyncedSpecials == 8);
    assert(sizeof(MsgRoundPatrolOrder) == sizeof(MsgHeader) + 16 + kMaxPatrolWaypoints * 12);
    assert(sizeof(MsgShipStanceSync) == sizeof(MsgHeader) + 12);
    assert(sizeof(MsgShipCombatHudSync) == sizeof(MsgHeader) + 8 + kMaxSyncedRocketSlots * 4 + kMaxSyncedSpecials * 12);
    assert(sizeof(MsgPilotXpSync) == sizeof(MsgHeader) + 8);
    assert(sizeof(MsgPilotPerkSync) == sizeof(MsgHeader) + 56);
}

void ShipInterpolatorSmoothsAndBounds() {
    assert(IsNewerSnapshotSeq(1u, 0u, false));
    assert(IsNewerSnapshotSeq(10u, 9u, true));
    assert(!IsNewerSnapshotSeq(9u, 9u, true));
    assert(!IsNewerSnapshotSeq(8u, 9u, true));
    assert(IsNewerSnapshotSeq(2u, 0xFFFFFFFEu, true));
    assert(!IsNewerSnapshotSeq(0xFFFFFFFEu, 2u, true));
    assert(IsAcceptedSnapshotSeq(1u, 0u, false));
    assert(IsAcceptedSnapshotSeq(10u, 9u, true));
    assert(IsAcceptedSnapshotSeq(9u, 9u, true));
    assert(!IsAcceptedSnapshotSeq(8u, 9u, true));
    assert(IsAcceptedSnapshotSeq(2u, 0xFFFFFFFEu, true));
    assert(IsAcceptedSnapshotSeq(0xFFFFFFFEu, 0xFFFFFFFEu, true));
    assert(!IsAcceptedSnapshotSeq(0xFFFFFFFEu, 2u, true));

    ShipMotionState st{};
    const float qId[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const float p0[3] = { 0.0f, 0.0f, 0.0f };
    const float p1[3] = { 5.0f, 0.0f, 0.0f };
    PushShipSnapshot(st, p0, qId, 1000u, false);
    st.snappedOnce = true;
    PushShipSnapshot(st, p1, qId, 1050u, false);
    assert(st.vel[0] > 99.0f && st.vel[0] < 101.0f);

    float outPos[3] = {};
    float outQuat[4] = {};
    const float cur[3] = { 5.0f, 0.0f, 0.0f };
    SampleShipTransform(st, cur, qId, 0.05f, 1075u, false, outPos, outQuat);
    assert(outPos[0] > 5.0f && outPos[0] < 7.6f);

    SampleShipTransform(st, cur, qId, 1.0f, 2050u, false, outPos, outQuat);
    assert(outPos[0] > 16.5f && outPos[0] < 17.5f);

    SampleShipTransform(st, cur, qId, 1.0f, 1100u, true, outPos, outQuat);
    assert(std::fabs(outPos[0] - 5.0f) < 0.01f);

    const float pFar[3] = { 500.0f, 0.0f, 0.0f };
    PushShipSnapshot(st, pFar, qId, 1100u, false);
    assert(st.vel[0] == 0.0f && st.vel[1] == 0.0f && st.vel[2] == 0.0f);
    SampleShipTransform(st, cur, qId, 0.05f, 1120u, false, outPos, outQuat);
    assert(std::fabs(outPos[0] - 500.0f) < 0.01f);

    const float qAnti[4] = { 0.0f, 0.0f, 0.0f, -1.0f };
    SlerpQuat(qId, qAnti, 0.5f, outQuat);
    const float qLen = std::sqrt(outQuat[0] * outQuat[0] + outQuat[1] * outQuat[1] +
                                 outQuat[2] * outQuat[2] + outQuat[3] * outQuat[3]);
    assert(std::fabs(qLen - 1.0f) < 1e-4f);
    assert(std::fabs(std::fabs(outQuat[3]) - 1.0f) < 1e-4f);
}

void ChatFormatAndDisconnectState() {
    assert(SanitizeChatText("   \t\r\n  ").empty());
    assert(SanitizeChatText("  hello|world\nfriend!  ") == "hello/world friend!");
    assert(SanitizeChatText(std::string(300, 'x'), 191).size() == 191);
    assert(SanitizeChatText("a\x01" "\x02" "b") == "ab");
    assert(TruncateUtf8("abłcd", 3) == "ab");
    assert(TruncateUtf8("abłcd", 4) == "abł");
    assert(SanitizeChatText("abłcd", 3) == "ab");
    assert(SanitizeChatText("abłcd", 4) == "abł");
    assert(SanitizeChatText("  \t abłcd", 4) == "abł");

    assert(FormatScreenChatLine("Arek", "   ").empty());
    assert(FormatScreenChatLine("Arek", "Attack|left") == "[CHAT] Arek: Attack/left");
    assert(FormatScreenChatLine("   ", "ping") == "[CHAT] Player: ping");

    assert(ResolveLobbyBannerKind(false, false, true, true, true) == LobbyBannerKind::PartnerDisconnected);
    assert(ResolveLobbyBannerKind(false, false, false, true, true) == LobbyBannerKind::StatusFailed);
    assert(ResolveLobbyBannerKind(false, true, false, false, true) == LobbyBannerKind::PartnerLeft);
    assert(ResolveLobbyBannerKind(false, true, false, false, false) == LobbyBannerKind::NextFleetMeanwhile);
    assert(ResolveLobbyBannerKind(false, false, false, false, false) == LobbyBannerKind::HintEdit);
    assert(ResolveLobbyBannerKind(true, true, false, false, true) == LobbyBannerKind::PartnerLeft);
}

void ShopAndHangarSyncLogic() {
    assert(kProtocolVersion == 27);
    assert(static_cast<uint8_t>(MsgType::StationStockDelta) == 38);
    assert(static_cast<uint8_t>(MsgType::CampaignSaveSyncAck) == 39);
    assert(sizeof(MsgCampaignSaveSyncAck) == sizeof(MsgHeader) + 16);
    assert(sizeof(MsgShipLoadoutSync) == sizeof(MsgHeader) + 4 + 1 + 1 + 2 + 32 + 32 + kMaxSyncedModulesPerShip * 32);
    assert(sizeof(MsgStationStockDelta) == sizeof(MsgHeader) + 1 + 3 + kMaxStationStockDeltas * sizeof(StationStockDeltaEntry));

    const std::vector<StationStockItem> before = {
        { "CG1", 6, false },
        { "SRM1", 12, false },
        { "Excalibur_pl0", 2, true },
    };
    const std::vector<StationStockItem> after = {
        { "CG1", 4, false },
        { "srm1", 12, false },
        { "Excalibur_pl0", 1, true },
        { "PC1", 1, false },
    };
    const auto deltas = ComputeStationStockDelta(before, after);
    assert(deltas.size() == 3);
    assert(deltas[0].name == "CG1" && deltas[0].countDelta == -2 && !deltas[0].isShip);
    assert(deltas[1].name == "PC1" && deltas[1].countDelta == 1 && !deltas[1].isShip);
    assert(deltas[2].name == "Excalibur_pl0" && deltas[2].countDelta == -1 && deltas[2].isShip);

    std::vector<StationStockItem> rebased = before;
    ApplyDeltaToStockSnapshot(rebased, { { "hc1", -1, false }, { "CG1", -1, false }, { "Excalibur_pl0", -2, true } });
    const auto afterConcurrent = ComputeStationStockDelta(rebased, {
        { "CG1", 4, false },
        { "SRM1", 12, false },
    });
    assert(afterConcurrent.size() == 1);
    assert(afterConcurrent[0].name == "CG1" && afterConcurrent[0].countDelta == -1 && !afterConcurrent[0].isShip);

    std::unordered_map<std::string, uint32_t> pilotToNetId = {
        { "ace", 1002u },
        { "corsair", 1003u },
    };
    const std::vector<HangarShipRecord> ships = {
        { reinterpret_cast<void*>(1), 1002u, "Excalibur_pl0", "", true },
        { reinterpret_cast<void*>(2), 0u,    "Gunslinger_pl0", "Ace", true },
        { reinterpret_cast<void*>(3), 1003u, "Naginata_pl0", "Corsair", false },
        { reinterpret_cast<void*>(4), 0u,    "Raptor_pl0", "Viper", true },
    };
    const auto acts = ReconcileHangarNetIds(1001u, ships, pilotToNetId);
    assert(acts.size() == 4);
    assert(acts[0].clearStaleTag && acts[0].assignedNetId == 1002u);
    assert(acts[1].renameToNetId && acts[1].assignedNetId == 1002u);
    assert(!acts[2].renameToNetId && !acts[2].clearStaleTag && acts[2].assignedNetId == 1003u);
    assert(acts[3].renameToNetId && acts[3].assignedNetId == 1004u);
    assert(pilotToNetId["viper"] == 1004u);
}

}

int main() {
    ProtocolPortalAndPatrolLayout();
    ShipInterpolatorSmoothsAndBounds();
    ChatFormatAndDisconnectState();
    ShopAndHangarSyncLogic();
    EveryHullHasASheetWithAllItsSlots();
    EveryShopItemHasAnImageAndStacksInTheStock();
    SwappedModulesReturnToTheStock();
    SwappedShipsLoseNothing();
    ModulesFindASuitableSlot();
    SellingGivesHalfBack();
    AutoEquipSellsWhatItReplaces();
    SquadPaintCoversTheWholeTeam();
    OnlyUsefulAddressesAreShown();
    ProfileSurvivesRoundTrip();
    InvalidValuesKeepDefaults();
    EveryUnitFitsTheEditor();
    SteppingWrapsAndComesBack();
    UnitActionsRespectBudget();
    std::printf("[PASS] test_lobby_model: all assertions passed\n");
    return 0;
}
