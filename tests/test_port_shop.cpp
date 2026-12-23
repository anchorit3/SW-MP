#include "../src/game/PortShop.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <limits>
#include <set>
#include <string>
#include <utility>

static int32_t CountIn(const std::vector<swmp::FleetInventoryItem>& vec, const char* name, bool isShip) {
    int32_t total = 0;
    for (const auto& it : vec) {
        if (it.isShip == isShip && it.name == name) total += it.count;
    }
    return total;
}

static void TestCatalogSanity() {
    const auto& catalog = swmp::GetPortShopCatalog();
    assert(!catalog.empty());
    size_t stdCount = 0;
    size_t bmCount = 0;
    std::set<std::pair<std::string, bool>> seen;
    for (const auto& item : catalog) {
        assert(!item.xmlName.empty());
        assert(!item.displayName.empty());
        assert(item.buyPrice > 0);
        assert(item.sellPrice == std::max<int32_t>(1, item.buyPrice / 2));
        assert(seen.insert({ item.xmlName, item.isShip }).second);
        if (item.tier == swmp::ShopTier::Standard) ++stdCount;
        else ++bmCount;
    }
    assert(stdCount > 20);
    assert(bmCount >= 10);
}

static void TestStandardBuySellAndOverflow() {
    swmp::CoopCampaignSave save = swmp::CreateStarterCampaignSave("shop_std", "P1", "P2");
    save.player1Fleet.credits = 50000;

    assert(!swmp::BuyPortShopItem(save, 1, "Wyvern_pl0", true, 1));
    assert(!swmp::BuyPortShopItem(save, 1, "Excalibur_pl0", true, 0));
    assert(!swmp::BuyPortShopItem(save, 1, "Excalibur_pl0", true, 10));

    assert(swmp::BuyPortShopItem(save, 1, "excalibur_pl0", true, 1));
    assert(save.player1Fleet.credits == 35000);
    assert(CountIn(save.player1Fleet.portStorage, "Excalibur_pl0", true) == 1);

    assert(swmp::BuyPortShopItem(save, 1, "lc2", false, 2));
    assert(save.player1Fleet.credits == 13000);
    assert(CountIn(save.player1Fleet.portStorage, "LC2", false) == 2);

    assert(swmp::SellPortItem(save, 1, "LC2", false, 1, true));
    assert(save.player1Fleet.credits == 18500);
    assert(CountIn(save.player1Fleet.portStorage, "LC2", false) == 1);

    save.player1Fleet.mothershipCargo.push_back({ "mystery_relic", 1, false });
    assert(swmp::SellPortItem(save, 1, "mystery_relic", false, 1, false));
    assert(save.player1Fleet.credits > 18500);

    save.player1Fleet.credits = std::numeric_limits<int32_t>::max();
    assert(!swmp::SellPortItem(save, 1, "LC2", false, 1, true));
}

static void TestBlackMarketProxyAndPermadeath() {
    swmp::CoopCampaignSave save = swmp::CreateStarterCampaignSave("shop_bm", "P1", "P2");
    save.player1Fleet.credits = 500000;
    save.player2Fleet.credits = 500000;

    assert(swmp::GetAvailableShopItems(save, 1, swmp::ShopTier::BlackMarket).empty());
    assert(!swmp::BuyBlackMarketItem(save, 1, 1, "Wyvern_pl0", true, 1));

    assert(swmp::HireCampaignMercenary(save, "merc_vesper", 1, ""));
    assert(!swmp::GetAvailableShopItems(save, 1, swmp::ShopTier::BlackMarket).empty());
    assert(swmp::GetAvailableShopItems(save, 2, swmp::ShopTier::BlackMarket).empty());

    const int32_t p1Before = save.player1Fleet.credits;
    assert(swmp::BuyBlackMarketItem(save, 1, 1, "Wyvern_pl0", true, 1));
    assert(save.player1Fleet.credits == p1Before - 200000);
    assert(CountIn(save.player1Fleet.portStorage, "Wyvern_pl0", true) == 1);

    assert(swmp::BuyBlackMarketItem(save, 1, 2, "RG1", false, 1));
    assert(save.player1Fleet.credits == p1Before - 295000);
    assert(save.player2Fleet.credits == 500000);
    assert(CountIn(save.player2Fleet.portStorage, "RG1", false) == 1);

    assert(!swmp::BuyBlackMarketItem(save, 2, 2, "RG1", false, 1));

    assert(swmp::MarkMercenaryDead(save.mercenaryPool, "merc_vesper"));
    assert(swmp::GetAvailableShopItems(save, 1, swmp::ShopTier::BlackMarket).empty());
    assert(!swmp::BuyBlackMarketItem(save, 1, 1, "RG1", false, 1));
}

static void TestLoanSellGuardAndCargoPacking() {
    swmp::CoopCampaignSave save = swmp::CreateStarterCampaignSave("shop_loan", "P1", "P2");
    save.player1Fleet.credits = 100000;
    save.player2Fleet.credits = 100000;
    save.player1Fleet.portStorage = { { "Excalibur_pl0", 1, true } };

    assert(swmp::LoanCampaignItem(save, 1, 2, "Excalibur_pl0", true, 1) > 0);
    assert(!swmp::SellPortItem(save, 2, "Excalibur_pl0", true, 1, true));

    assert(swmp::MoveItemPortToCargo(save, 2, "Excalibur_pl0", true, 1));
    assert(CountIn(save.player2Fleet.mothershipCargo, "Excalibur_pl0", true) == 1);
    assert(!swmp::SellPortItem(save, 2, "Excalibur_pl0", true, 1, false));

    assert(swmp::BuyPortShopItem(save, 2, "Excalibur_pl0", true, 1));
    assert(swmp::SellPortItem(save, 2, "Excalibur_pl0", true, 1, true));
    assert(!swmp::SellPortItem(save, 2, "Excalibur_pl0", true, 1, false));

    assert(swmp::MoveItemCargoToPort(save, 2, "Excalibur_pl0", true, 1));
    assert(CountIn(save.player2Fleet.portStorage, "Excalibur_pl0", true) == 1);
    assert(!swmp::MoveItemCargoToPort(save, 2, "Excalibur_pl0", true, 1));
}

static void TestPortModuleMounting() {
    swmp::CoopCampaignSave save = swmp::CreateStarterCampaignSave("shop_mount", "P1", "P2");
    save.player1Fleet.credits = 100000;
    save.player1Fleet.portStorage = {
        { "LC2", 2, false },
        { "AC2", 1, false },
        { "SRM2", 3, false },
        { "ShAmp1", 3, false },
        { "Turret_BG1", 1, false },
        { "Turret_BG2", 1, false },
        { "BS_ShAmp1", 6, false },
    };

    assert(swmp::ClassifyPortModule("LC2") == swmp::PortModuleCategory::BigGun);
    assert(swmp::ClassifyPortModule("AC2") == swmp::PortModuleCategory::SmallGun);
    assert(swmp::ClassifyPortModule("SRM2") == swmp::PortModuleCategory::Rocket);
    assert(swmp::ClassifyPortModule("ShAmp1") == swmp::PortModuleCategory::FighterSystem);
    assert(swmp::ClassifyPortModule("Turret_BG2") == swmp::PortModuleCategory::BaseTurret);
    assert(swmp::ClassifyPortModule("BS_ShAmp1") == swmp::PortModuleCategory::BaseSystem);
    assert(swmp::ClassifyPortModule("nonexistent_mod") == swmp::PortModuleCategory::Unknown);

    assert(swmp::HireCampaignMercenary(save, "merc_kestrel", 1, ""));
    assert(!swmp::MountCampaignPilotModule(save, 1, "merc_kestrel", "LC2"));

    assert(swmp::MountCampaignPilotModule(save, 1, "Ace", "LC2"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "LC2"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "AC2"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "Turret_BG2"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "BS_ShAmp1"));
    assert(swmp::MountCampaignPilotModule(save, 1, "Ace", "SRM2"));
    assert(swmp::MountCampaignPilotModule(save, 1, "Ace", "SRM2"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "SRM2"));
    assert(swmp::MountCampaignPilotModule(save, 1, "Ace", "ShAmp1"));
    assert(swmp::MountCampaignPilotModule(save, 1, "Ace", "ShAmp1"));
    assert(!swmp::MountCampaignPilotModule(save, 1, "Ace", "ShAmp1"));

    assert(swmp::UnmountCampaignPilotModule(save, 1, "Ace", "LC2"));
    assert(!swmp::UnmountCampaignPilotModule(save, 1, "Ace", "RG1"));
    assert(CountIn(save.player1Fleet.portStorage, "LC2", false) == 2);

    assert(save.player1Fleet.mothershipModules.size() == 4);
    assert(!swmp::MountCampaignMothershipModule(save, 1, "Turret_BG1"));
    assert(!swmp::MountCampaignMothershipModule(save, 1, "LC2"));
    assert(swmp::UnmountCampaignMothershipModule(save, 1, "Turret_BG1"));
    assert(swmp::MountCampaignMothershipModule(save, 1, "Turret_BG2"));
    assert(!swmp::MountCampaignMothershipModule(save, 1, "Turret_BG1"));

    for (int i = 0; i < 5; ++i) {
        assert(swmp::MountCampaignMothershipModule(save, 1, "BS_ShAmp1"));
    }
    assert(!swmp::MountCampaignMothershipModule(save, 1, "BS_ShAmp1"));
    assert(save.player1Fleet.mothershipModules.size() == 9);
    for (int i = 0; i < 3; ++i) {
        assert(swmp::UnmountCampaignMothershipModule(save, 1, "Turret_BG1"));
    }
    assert(swmp::UnmountCampaignMothershipModule(save, 1, "Turret_BG2"));
    assert(save.player1Fleet.mothershipModules.size() == 5);

    swmp::CoopCampaignSave swapSave = swmp::CreateStarterCampaignSave("shop_swap", "P1", "P2");
    swapSave.player1Fleet.portStorage = {
        { "LC2", 1, false },
        { "SRM2", 2, false },
        { "ShAmp1", 2, false },
        { "Brigand_pl0", 1, true },
    };
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "LC2"));
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "SRM2"));
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "SRM2"));
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "ShAmp1"));
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "ShAmp1"));
    assert(swmp::AssignCampaignPilotHull(swapSave, 1, "Ace", "Brigand_pl0"));
    assert(CountIn(swapSave.player1Fleet.portStorage, "excalibur_pl0", true) == 1);
    assert(CountIn(swapSave.player1Fleet.portStorage, "LC2", false) == 1);
    assert(CountIn(swapSave.player1Fleet.portStorage, "SRM2", false) == 2);
    assert(CountIn(swapSave.player1Fleet.portStorage, "ShAmp1", false) == 2);
    for (const auto& p : swapSave.player1Fleet.pilots) {
        if (p.pilotId == "Ace") {
            assert(p.shipHull == "Brigand_pl0" && p.mountedModules.empty());
        }
    }
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "LC2"));
    assert(swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "ShAmp1"));
    assert(!swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "SRM2"));
    assert(!swmp::MountCampaignPilotModule(swapSave, 1, "Ace", "ShAmp1"));
}

int main() {
    TestCatalogSanity();
    TestStandardBuySellAndOverflow();
    TestBlackMarketProxyAndPermadeath();
    TestLoanSellGuardAndCargoPacking();
    TestPortModuleMounting();
    std::printf("[PASS] test_port_shop: all assertions passed\n");
    return 0;
}
