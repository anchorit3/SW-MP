#include "PortShop.h"
#include "HangarCatalog.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace swmp {

namespace {

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool IsBlackMarketHull(const char* xmlName) {
    if (!xmlName) return false;
    static constexpr const char* kList[] = {
        "Excalibur_wolf0",
        "Hrimturs_pl0",
        "Wyvern_pl0",
        "Gunslinger_pl0",
    };
    for (const char* entry : kList) {
        if (EqualsIgnoreCase(xmlName, entry)) return true;
    }
    return false;
}

bool IsBlackMarketModule(const char* xmlName) {
    if (!xmlName) return false;
    static constexpr const char* kList[] = {
        "PLC1", "RG1", "PC2", "PLC2",
        "AC3", "MIRV2",
        "Turret_BG10", "Turret_BG9", "Turret_BG6",
        "ECM4", "ShAmp3", "LRS4", "ALS1",
        "BS_ECM3", "BS_RBot3", "BS_ShAmp3",
    };
    for (const char* entry : kList) {
        if (EqualsIgnoreCase(xmlName, entry)) return true;
    }
    return false;
}

FleetProfile* GetFleet(CoopCampaignSave& save, uint8_t playerIndex) {
    if (playerIndex == 1u) return &save.player1Fleet;
    if (playerIndex == 2u) return &save.player2Fleet;
    return nullptr;
}

int64_t CountStorage(const std::vector<FleetInventoryItem>& storage,
                     const std::string& itemName,
                     bool isShip) {
    int64_t total = 0;
    for (const auto& it : storage) {
        if (it.isShip == isShip && EqualsIgnoreCase(it.name, itemName) && it.count > 0) {
            total += it.count;
        }
    }
    return total;
}

bool CanMergeStorage(const std::vector<FleetInventoryItem>& storage,
                     const std::string& itemName,
                     bool isShip,
                     int32_t count) {
    if (count <= 0 || itemName.empty()) return false;
    const int64_t existing = CountStorage(storage, itemName, isShip);
    return existing + static_cast<int64_t>(count) <= std::numeric_limits<int32_t>::max();
}

bool ConsumeStorage(std::vector<FleetInventoryItem>& storage,
                    const std::string& itemName,
                    bool isShip,
                    int32_t count) {
    if (count <= 0 || CountStorage(storage, itemName, isShip) < count) return false;
    int32_t remaining = count;
    for (auto it = storage.begin(); it != storage.end() && remaining > 0; ) {
        if (it->isShip == isShip && EqualsIgnoreCase(it->name, itemName) && it->count > 0) {
            const int32_t take = std::min(remaining, it->count);
            it->count -= take;
            remaining -= take;
            if (it->count <= 0) {
                it = storage.erase(it);
                continue;
            }
        }
        ++it;
    }
    return remaining == 0;
}

bool MergeStorage(std::vector<FleetInventoryItem>& storage,
                  const std::string& itemName,
                  bool isShip,
                  int32_t count) {
    if (!CanMergeStorage(storage, itemName, isShip, count)) return false;
    for (auto& it : storage) {
        if (it.isShip == isShip && EqualsIgnoreCase(it.name, itemName)) {
            it.count += count;
            return true;
        }
    }
    storage.push_back(FleetInventoryItem{ itemName, count, isShip });
    return true;
}

const HullSpec* LookupHullSpec(const std::string& hullXml) {
    size_t hullCount = 0;
    const HullSpec* hulls = GetHullCatalog(hullCount);
    for (size_t i = 0; i < hullCount; ++i) {
        if (hulls[i].xmlName && EqualsIgnoreCase(hullXml, hulls[i].xmlName)) {
            return &hulls[i];
        }
        size_t skinCount = 0;
        const HullSkinSpec* skins = GetHullSkins(static_cast<uint8_t>(i), skinCount);
        for (size_t s = 0; s < skinCount; ++s) {
            if (skins[s].xmlName && EqualsIgnoreCase(hullXml, skins[s].xmlName)) {
                return &hulls[i];
            }
        }
    }
    return nullptr;
}

size_t CountMountedByCategory(const std::vector<std::string>& mounted, PortModuleCategory cat) {
    size_t count = 0;
    for (const auto& mod : mounted) {
        if (ClassifyPortModule(mod) == cat) {
            ++count;
        }
    }
    return count;
}

bool TableContainsModule(const ModuleSpec* (*getter)(size_t&), const std::string& xmlName) {
    size_t count = 0;
    const ModuleSpec* mods = getter(count);
    for (size_t i = 1; i < count; ++i) {
        if (mods[i].xmlName && EqualsIgnoreCase(mods[i].xmlName, xmlName)) {
            return true;
        }
    }
    return false;
}

bool PlayerHasBlackMarketAccess(const CoopCampaignSave& save, uint8_t playerIndex) {
    const BlackMarketCoopStatus st = EvaluateCampaignBlackMarket(save);
    if (playerIndex == 1u) return st.p1HasAccess;
    if (playerIndex == 2u) return st.p2HasAccess;
    return false;
}

} // namespace

PortModuleCategory ClassifyPortModule(const std::string& xmlName) {
    if (xmlName.empty()) return PortModuleCategory::Unknown;
    if (TableContainsModule(&GetBigGunCatalog, xmlName)) return PortModuleCategory::BigGun;
    if (TableContainsModule(&GetSmallGunCatalog, xmlName)) return PortModuleCategory::SmallGun;
    if (TableContainsModule(&GetRocketCatalog, xmlName)) return PortModuleCategory::Rocket;
    if (TableContainsModule(&GetFighterSystemCatalog, xmlName)) return PortModuleCategory::FighterSystem;
    if (TableContainsModule(&GetTurretCatalog, xmlName)) return PortModuleCategory::BaseTurret;
    if (TableContainsModule(&GetBaseSystemCatalog, xmlName)) return PortModuleCategory::BaseSystem;
    return PortModuleCategory::Unknown;
}

const std::vector<PortShopItem>& GetPortShopCatalog() {
    static const std::vector<PortShopItem> kCatalog = [] {
        std::vector<PortShopItem> out;
        auto addUnique = [&](const PortShopItem& item) {
            if (item.xmlName.empty() || item.buyPrice <= 0) return;
            for (const auto& existing : out) {
                if (existing.isShip == item.isShip && EqualsIgnoreCase(existing.xmlName, item.xmlName)) {
                    return;
                }
            }
            out.push_back(item);
        };

        size_t count = 0;
        const HullSpec* hulls = GetHullCatalog(count);
        for (size_t i = 0; i < count; ++i) {
            if (!hulls[i].xmlName || !hulls[i].xmlName[0]) continue;
            const int32_t buy = static_cast<int32_t>(std::min<uint32_t>(hulls[i].cost, std::numeric_limits<int32_t>::max()));
            PortShopItem item;
            item.xmlName = hulls[i].xmlName;
            item.displayName = hulls[i].displayName ? hulls[i].displayName : hulls[i].xmlName;
            item.isShip = true;
            item.buyPrice = buy;
            item.sellPrice = std::max<int32_t>(1, buy / 2);
            item.tier = IsBlackMarketHull(hulls[i].xmlName) ? ShopTier::BlackMarket : ShopTier::Standard;
            addUnique(item);
        }

        auto addModules = [&](const ModuleSpec* (*getter)(size_t&)) {
            size_t mCount = 0;
            const ModuleSpec* mods = getter(mCount);
            for (size_t i = 1; i < mCount; ++i) {
                if (!mods[i].xmlName || !mods[i].xmlName[0]) continue;
                const int32_t buy = static_cast<int32_t>(std::min<uint32_t>(mods[i].cost, std::numeric_limits<int32_t>::max()));
                PortShopItem item;
                item.xmlName = mods[i].xmlName;
                item.displayName = mods[i].displayName ? mods[i].displayName : mods[i].xmlName;
                item.isShip = false;
                item.buyPrice = buy;
                item.sellPrice = std::max<int32_t>(1, buy / 2);
                item.tier = IsBlackMarketModule(mods[i].xmlName) ? ShopTier::BlackMarket : ShopTier::Standard;
                addUnique(item);
            }
        };

        addModules(&GetBigGunCatalog);
        addModules(&GetSmallGunCatalog);
        addModules(&GetRocketCatalog);
        addModules(&GetTurretCatalog);
        addModules(&GetFighterSystemCatalog);
        addModules(&GetBaseSystemCatalog);
        return out;
    }();
    return kCatalog;
}

const PortShopItem* FindPortShopItem(const std::string& xmlName, bool isShip) {
    if (xmlName.empty()) return nullptr;
    for (const auto& item : GetPortShopCatalog()) {
        if (item.isShip == isShip && EqualsIgnoreCase(item.xmlName, xmlName)) {
            return &item;
        }
    }
    return nullptr;
}

std::vector<PortShopItem> GetAvailableShopItems(const CoopCampaignSave& save,
                                                uint8_t viewerPlayer,
                                                ShopTier tier) {
    std::vector<PortShopItem> out;
    if (viewerPlayer != 1u && viewerPlayer != 2u) return out;
    if (tier == ShopTier::BlackMarket && !PlayerHasBlackMarketAccess(save, viewerPlayer)) {
        return out;
    }
    for (const auto& item : GetPortShopCatalog()) {
        if (item.tier == tier) {
            out.push_back(item);
        }
    }
    return out;
}

bool BuyPortShopItem(CoopCampaignSave& save,
                     uint8_t buyerPlayer,
                     const std::string& xmlName,
                     bool isShip,
                     int32_t count) {
    FleetProfile* buyerFleet = GetFleet(save, buyerPlayer);
    if (!buyerFleet || count <= 0) return false;
    const PortShopItem* item = FindPortShopItem(xmlName, isShip);
    if (!item || item->tier != ShopTier::Standard || item->buyPrice <= 0) return false;

    const int64_t totalCost = static_cast<int64_t>(item->buyPrice) * static_cast<int64_t>(count);
    if (buyerFleet->credits < 0 || totalCost > static_cast<int64_t>(buyerFleet->credits)) return false;
    if (!CanMergeStorage(buyerFleet->portStorage, item->xmlName, isShip, count)) return false;

    buyerFleet->credits -= static_cast<int32_t>(totalCost);
    MergeStorage(buyerFleet->portStorage, item->xmlName, isShip, count);
    ++buyerFleet->revision;
    ++save.revision;
    return true;
}

bool BuyBlackMarketItem(CoopCampaignSave& save,
                        uint8_t buyerPlayer,
                        uint8_t recipientPlayer,
                        const std::string& xmlName,
                        bool isShip,
                        int32_t count) {
    FleetProfile* buyerFleet = GetFleet(save, buyerPlayer);
    FleetProfile* recipientFleet = GetFleet(save, recipientPlayer);
    if (!buyerFleet || !recipientFleet || count <= 0) return false;
    if (!PlayerHasBlackMarketAccess(save, buyerPlayer)) return false;

    const PortShopItem* item = FindPortShopItem(xmlName, isShip);
    if (!item || item->tier != ShopTier::BlackMarket || item->buyPrice <= 0) return false;

    const int64_t totalCost = static_cast<int64_t>(item->buyPrice) * static_cast<int64_t>(count);
    if (buyerFleet->credits < 0 || totalCost > static_cast<int64_t>(buyerFleet->credits)) return false;
    if (!CanMergeStorage(recipientFleet->portStorage, item->xmlName, isShip, count)) return false;

    buyerFleet->credits -= static_cast<int32_t>(totalCost);
    MergeStorage(recipientFleet->portStorage, item->xmlName, isShip, count);
    ++buyerFleet->revision;
    if (recipientFleet != buyerFleet) {
        ++recipientFleet->revision;
    }
    ++save.revision;
    return true;
}

bool SellPortItem(CoopCampaignSave& save,
                  uint8_t playerIndex,
                  const std::string& xmlName,
                  bool isShip,
                  int32_t count,
                  bool fromPortStorage) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || xmlName.empty() || count <= 0) return false;

    auto& srcStorage = fromPortStorage ? fleet->portStorage : fleet->mothershipCargo;
    const int64_t srcCount = CountStorage(srcStorage, xmlName, isShip);
    if (srcCount < static_cast<int64_t>(count)) return false;

    const int64_t totalOwnedOrHeld =
        CountStorage(fleet->portStorage, xmlName, isShip) +
        CountStorage(fleet->mothershipCargo, xmlName, isShip);
    int64_t activelyBorrowed = 0;
    for (const auto& rec : save.loanLedger.records) {
        if (rec.active && rec.borrowerPlayer == playerIndex &&
            rec.isShip == isShip && EqualsIgnoreCase(rec.itemName, xmlName) && rec.count > 0) {
            activelyBorrowed += rec.count;
        }
    }
    if (totalOwnedOrHeld - activelyBorrowed < static_cast<int64_t>(count)) {
        return false;
    }

    const PortShopItem* item = FindPortShopItem(xmlName, isShip);
    const int32_t unitSellPrice = item
        ? item->sellPrice
        : std::max<int32_t>(1, static_cast<int32_t>(LookupSalvageCreditValue(xmlName.c_str()) / 2u));
    const int64_t proceeds = static_cast<int64_t>(unitSellPrice) * static_cast<int64_t>(count);
    const int64_t baseCredits = static_cast<int64_t>(std::max<int32_t>(0, fleet->credits));
    if (baseCredits + proceeds > std::numeric_limits<int32_t>::max()) return false;

    if (!ConsumeStorage(srcStorage, xmlName, isShip, count)) return false;
    fleet->credits = static_cast<int32_t>(baseCredits + proceeds);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool MoveItemPortToCargo(CoopCampaignSave& save,
                         uint8_t playerIndex,
                         const std::string& xmlName,
                         bool isShip,
                         int32_t count) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || xmlName.empty() || count <= 0) return false;
    if (CountStorage(fleet->portStorage, xmlName, isShip) < static_cast<int64_t>(count)) return false;
    if (!CanMergeStorage(fleet->mothershipCargo, xmlName, isShip, count)) return false;

    if (!ConsumeStorage(fleet->portStorage, xmlName, isShip, count)) return false;
    MergeStorage(fleet->mothershipCargo, xmlName, isShip, count);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool MoveItemCargoToPort(CoopCampaignSave& save,
                         uint8_t playerIndex,
                         const std::string& xmlName,
                         bool isShip,
                         int32_t count) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || xmlName.empty() || count <= 0) return false;
    if (CountStorage(fleet->mothershipCargo, xmlName, isShip) < static_cast<int64_t>(count)) return false;
    if (!CanMergeStorage(fleet->portStorage, xmlName, isShip, count)) return false;

    if (!ConsumeStorage(fleet->mothershipCargo, xmlName, isShip, count)) return false;
    MergeStorage(fleet->portStorage, xmlName, isShip, count);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool MountCampaignPilotModule(CoopCampaignSave& save,
                              uint8_t playerIndex,
                              const std::string& pilotId,
                              const std::string& moduleXml) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || pilotId.empty() || moduleXml.empty()) return false;

    FleetPilotProfile* target = nullptr;
    for (auto& p : fleet->pilots) {
        if (!p.dead && !p.isMothershipPilot && EqualsIgnoreCase(p.pilotId, pilotId)) {
            target = &p;
            break;
        }
    }
    if (!target || target->shipHull.empty()) return false;

    const PortModuleCategory cat = ClassifyPortModule(moduleXml);
    const HullSpec* hull = LookupHullSpec(target->shipHull);
    if (!hull) return false;
    size_t typeLimit = 0;
    switch (cat) {
    case PortModuleCategory::BigGun:        typeLimit = hull->bigGuns; break;
    case PortModuleCategory::SmallGun:      typeLimit = hull->smallGuns; break;
    case PortModuleCategory::Rocket:        typeLimit = hull->rockets; break;
    case PortModuleCategory::FighterSystem: typeLimit = hull->systems; break;
    default:
        return false;
    }
    if (CountMountedByCategory(target->mountedModules, cat) >= typeLimit) return false;
    if (!ConsumeStorage(fleet->portStorage, moduleXml, false, 1)) return false;

    const PortShopItem* canonical = FindPortShopItem(moduleXml, false);
    target->mountedModules.push_back(canonical ? canonical->xmlName : moduleXml);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool UnmountCampaignPilotModule(CoopCampaignSave& save,
                                uint8_t playerIndex,
                                const std::string& pilotId,
                                const std::string& moduleXml) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || pilotId.empty() || moduleXml.empty()) return false;

    FleetPilotProfile* target = nullptr;
    for (auto& p : fleet->pilots) {
        if (!p.dead && !p.isMothershipPilot && EqualsIgnoreCase(p.pilotId, pilotId)) {
            target = &p;
            break;
        }
    }
    if (!target) return false;

    auto it = std::find_if(target->mountedModules.begin(), target->mountedModules.end(),
                           [&](const std::string& m) { return EqualsIgnoreCase(m, moduleXml); });
    if (it == target->mountedModules.end()) return false;
    const std::string removedName = *it;
    if (!CanMergeStorage(fleet->portStorage, removedName, false, 1)) return false;

    target->mountedModules.erase(it);
    MergeStorage(fleet->portStorage, removedName, false, 1);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool MountCampaignMothershipModule(CoopCampaignSave& save,
                                   uint8_t playerIndex,
                                   const std::string& moduleXml) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || moduleXml.empty()) return false;
    const PortModuleCategory cat = ClassifyPortModule(moduleXml);
    size_t typeLimit = 0;
    switch (cat) {
    case PortModuleCategory::BaseTurret: typeLimit = kMaxBaseTurrets; break;
    case PortModuleCategory::BaseSystem: typeLimit = kMaxBaseSystems; break;
    default:
        return false;
    }
    if (CountMountedByCategory(fleet->mothershipModules, cat) >= typeLimit) return false;
    if (!ConsumeStorage(fleet->portStorage, moduleXml, false, 1)) return false;

    const PortShopItem* canonical = FindPortShopItem(moduleXml, false);
    fleet->mothershipModules.push_back(canonical ? canonical->xmlName : moduleXml);
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool UnmountCampaignMothershipModule(CoopCampaignSave& save,
                                     uint8_t playerIndex,
                                     const std::string& moduleXml) {
    FleetProfile* fleet = GetFleet(save, playerIndex);
    if (!fleet || moduleXml.empty()) return false;
    auto it = std::find_if(fleet->mothershipModules.begin(), fleet->mothershipModules.end(),
                           [&](const std::string& m) { return EqualsIgnoreCase(m, moduleXml); });
    if (it == fleet->mothershipModules.end()) return false;
    const std::string removedName = *it;
    if (!CanMergeStorage(fleet->portStorage, removedName, false, 1)) return false;

    fleet->mothershipModules.erase(it);
    MergeStorage(fleet->portStorage, removedName, false, 1);
    ++fleet->revision;
    ++save.revision;
    return true;
}

} // namespace swmp
