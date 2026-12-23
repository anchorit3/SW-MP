#include "FleetEditor.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace swmp::fleet {

namespace {

constexpr int kAutoEquipAttempts = 6;

struct Choice {
    uint8_t* value = nullptr;
    size_t   count = 0;
};

const PilotSlotLoadout& Pilot(const PlayerFleetConfig& fleet, size_t unit) {
    return fleet.pilots[unit - 1];
}

PilotSlotLoadout& Pilot(PlayerFleetConfig& fleet, size_t unit) {
    return fleet.pilots[unit - 1];
}

Choice ChoiceFor(PlayerFleetConfig& fleet, size_t unit, Row row) {
    Choice choice;
    BaseLoadout& base = fleet.base;
    if (unit == kBaseUnit) {
        switch (row.field) {
        case Field::Commander:
            choice.value = &base.pilotIdx;
            GetBasePilotCatalog(choice.count);
            break;
        case Field::PilotVariant:
            choice.value = &base.pilotVariant;
            choice.count = 2;
            break;
        case Field::BaseHull:
            choice.value = &base.hullVariant;
            GetBaseVariantCatalog(choice.count);
            break;
        case Field::Turret:
            choice.value = &base.turrets[row.slot];
            GetTurretCatalog(choice.count);
            break;
        case Field::BaseSystem:
            choice.value = &base.systems[row.slot];
            GetBaseSystemCatalog(choice.count);
            break;
        default:
            break;
        }
        return choice;
    }

    PilotSlotLoadout& pilot = Pilot(fleet, unit);
    switch (row.field) {
    case Field::Pilot:
        choice.value = &pilot.pilotIdx;
        GetFighterPilotCatalog(choice.count);
        break;
    case Field::PilotVariant:
        choice.value = &pilot.pilotVariant;
        choice.count = 2;
        break;
    case Field::Hull:
        choice.value = &pilot.hullIdx;
        GetHullCatalog(choice.count);
        break;
    case Field::Skin:
        choice.value = &pilot.skinIdx;
        GetHullSkins(pilot.hullIdx, choice.count);
        break;
    case Field::BigGun:
        choice.value = &pilot.bigGuns[row.slot];
        GetBigGunCatalog(choice.count);
        break;
    case Field::SmallGun:
        choice.value = &pilot.smallGuns[row.slot];
        GetSmallGunCatalog(choice.count);
        break;
    case Field::Rocket:
        choice.value = &pilot.rockets[row.slot];
        GetRocketCatalog(choice.count);
        break;
    case Field::System:
        choice.value = &pilot.systems[row.slot];
        GetFighterSystemCatalog(choice.count);
        break;
    default:
        break;
    }
    return choice;
}

template <typename Spec>
RowValue Priced(const Spec& spec, size_t index) {
    return {spec.xmlName, spec.displayName, spec.cost, index};
}

const ModuleSpec* ModuleCatalog(Field field, size_t& count) {
    switch (field) {
    case Field::Turret:     return GetTurretCatalog(count);
    case Field::BaseSystem: return GetBaseSystemCatalog(count);
    case Field::BigGun:     return GetBigGunCatalog(count);
    case Field::SmallGun:   return GetSmallGunCatalog(count);
    case Field::Rocket:     return GetRocketCatalog(count);
    default:                return GetFighterSystemCatalog(count);
    }
}

constexpr Field kTradedFields[] = {Field::Hull, Field::SmallGun, Field::BigGun, Field::Turret,
                                   Field::Rocket, Field::System, Field::BaseSystem};

size_t CatalogSize(Field field) {
    size_t count = 0;
    if (field == Field::Hull) {
        GetHullCatalog(count);
    } else {
        ModuleCatalog(field, count);
    }
    return count;
}

size_t DisplayOrder(Field field) {
    return static_cast<size_t>(std::find(std::begin(kTradedFields), std::end(kTradedFields), field) - std::begin(kTradedFields));
}

Stock::iterator FindInStock(Stock& stock, Field field, size_t index) {
    return std::find_if(stock.begin(), stock.end(),
                        [&](const StockItem& item) { return item.field == field && item.index == index; });
}

bool HasSlot(const PlayerFleetConfig& fleet, size_t unit, Row row) {
    const auto rows = ModuleRows(fleet, unit);
    return std::any_of(rows.begin(), rows.end(), [&](const Row& other) { return other.field == row.field && other.slot == row.slot; });
}

void TakeHullOrBuyIt(Holdings& holdings, size_t unit) {
    PilotSlotLoadout& pilot = Pilot(holdings.fleet, unit);
    StripPilotModules(pilot);
    TakeFromStock(holdings.stock, Field::Hull, pilot.hullIdx);
    pilot.active = 1;
}

uint32_t LossOnSale(Field field, size_t index) {
    const uint32_t cost = DescribeItem(field, index).cost;
    return cost - SalePrice(cost);
}

uint32_t LossOnReplacedModules(const PlayerFleetConfig& before, const PlayerFleetConfig& after, size_t unit) {
    Stock kept;
    for (const Row row : ModuleRows(after, unit)) AddToStock(kept, row.field, ReadRow(after, unit, row).index);
    uint32_t loss = 0;
    for (const Row row : ModuleRows(before, unit)) {
        const size_t index = ReadRow(before, unit, row).index;
        if (IsTradable(row.field, index) && !TakeFromStock(kept, row.field, index)) loss += LossOnSale(row.field, index);
    }
    return loss;
}

Holdings AutoEquipped(const Holdings& holdings, size_t unit, uint32_t available) {
    Holdings equipped = holdings;
    PlayerFleetConfig& fleet = equipped.fleet;
    if (unit == kBaseUnit) {
        AutoEquipBaseLoadout(fleet.base, ComputeAutoEquipBudgetForBase(fleet, available));
    } else {
        AutoEquipPilotSlot(Pilot(fleet, unit), ComputeAutoEquipBudgetForPilot(fleet, unit - 1, available));
    }
    SanitizeFleetConfig(fleet);
    equipped.saleLosses += LossOnReplacedModules(holdings.fleet, fleet, unit);
    return equipped;
}

void AppendSlots(std::vector<Row>& rows, Field field, size_t count) {
    for (size_t slot = 0; slot < count; ++slot) rows.push_back({field, slot});
}

}

bool IsUnitActive(const PlayerFleetConfig& fleet, size_t unit) {
    return unit == kBaseUnit || (unit < kUnitCount && Pilot(fleet, unit).active != 0);
}

uint32_t UnitCost(const PlayerFleetConfig& fleet, size_t unit) {
    return unit == kBaseUnit ? ComputeBaseCost(fleet.base) : ComputePilotSlotCost(Pilot(fleet, unit));
}

std::vector<Row> RowsForUnit(const PlayerFleetConfig& fleet, size_t unit) {
    std::vector<Row> rows;
    if (!IsUnitActive(fleet, unit)) return rows;
    if (unit == kBaseUnit) {
        rows.push_back({Field::Commander, 0});
        if (PilotHasAltVariant(GetBasePilotSpecSafe(fleet.base.pilotIdx).xmlName)) rows.push_back({Field::PilotVariant, 0});
        rows.push_back({Field::BaseHull, 0});
        AppendSlots(rows, Field::Turret, kMaxBaseTurrets);
        AppendSlots(rows, Field::BaseSystem, kMaxBaseSystems);
        return rows;
    }
    const PilotSlotLoadout& pilot = Pilot(fleet, unit);
    const HullSpec& hull = GetHullSpecSafe(pilot.hullIdx);
    rows.push_back({Field::Pilot, 0});
    if (PilotHasAltVariant(GetFighterPilotSpecSafe(pilot.pilotIdx).xmlName)) rows.push_back({Field::PilotVariant, 0});
    rows.push_back({Field::Hull, 0});
    rows.push_back({Field::Skin, 0});
    AppendSlots(rows, Field::BigGun, hull.bigGuns);
    AppendSlots(rows, Field::SmallGun, hull.smallGuns);
    AppendSlots(rows, Field::Rocket, hull.rockets);
    AppendSlots(rows, Field::System, hull.systems);
    return rows;
}

RowValue ReadRow(const PlayerFleetConfig& fleet, size_t unit, Row row) {
    PlayerFleetConfig copy = fleet;
    const Choice choice = ChoiceFor(copy, unit, row);
    if (!choice.value) return {};
    const uint8_t index = *choice.value;
    switch (row.field) {
    case Field::Commander:
        return Priced(GetBasePilotSpecSafe(index), index);
    case Field::Pilot:
        return Priced(GetFighterPilotSpecSafe(index), index);
    case Field::Hull:
        return Priced(GetHullSpecSafe(index), index);
    case Field::Turret:
        return Priced(GetTurretSpecSafe(index), index);
    case Field::BaseSystem:
        return Priced(GetBaseSystemSpecSafe(index), index);
    case Field::BigGun:
        return Priced(GetBigGunSpecSafe(index), index);
    case Field::SmallGun:
        return Priced(GetSmallGunSpecSafe(index), index);
    case Field::Rocket:
        return Priced(GetRocketSpecSafe(index), index);
    case Field::System:
        return Priced(GetFighterSystemSpecSafe(index), index);
    case Field::BaseHull: {
        const BaseVariantSpec& spec = GetBaseVariantSpecSafe(index);
        return {spec.xmlName, spec.displayName, 0, index};
    }
    case Field::Skin: {
        size_t count = 0;
        const HullSkinSpec* skins = GetHullSkins(Pilot(fleet, unit).hullIdx, count);
        const HullSkinSpec& skin = skins[index < count ? index : 0];
        return {skin.xmlName, skin.displayName, 0, index};
    }
    case Field::PilotVariant:
        return {"", index ? "B" : "A", 0, index};
    }
    return {};
}

void StepRow(PlayerFleetConfig& fleet, size_t unit, Row row, int step) {
    const Choice choice = ChoiceFor(fleet, unit, row);
    if (!choice.value || choice.count == 0) return;
    const int count = static_cast<int>(choice.count);
    *choice.value = static_cast<uint8_t>(((*choice.value + step) % count + count) % count);
    SanitizeFleetConfig(fleet);
}

bool IsModuleField(Field field) {
    return field >= Field::Turret;
}

Category CategoryOf(Field field) {
    switch (field) {
    case Field::Hull:
        return Category::Hulls;
    case Field::Turret:
    case Field::BigGun:
    case Field::SmallGun:
        return Category::Guns;
    case Field::Rocket:
        return Category::Rockets;
    case Field::System:
    case Field::BaseSystem:
        return Category::Systems;
    default:
        return Category::All;
    }
}

std::vector<Row> ModuleRows(const PlayerFleetConfig& fleet, size_t unit) {
    std::vector<Row> modules;
    for (const Row row : RowsForUnit(fleet, unit)) {
        if (IsModuleField(row.field)) modules.push_back(row);
    }
    return modules;
}

std::vector<ShopItem> ShopItems(Category category) {
    std::vector<ShopItem> items;
    for (const Field field : kTradedFields) {
        if (category != Category::All && category != CategoryOf(field)) continue;
        for (size_t index = 0; index < CatalogSize(field); ++index) {
            if (IsTradable(field, index)) items.push_back({field, DescribeItem(field, index)});
        }
    }
    return items;
}

std::vector<RowValue> PilotRoster(size_t unit) {
    size_t count = 0;
    const PilotSpec* pilots = unit == kBaseUnit ? GetBasePilotCatalog(count) : GetFighterPilotCatalog(count);
    std::vector<RowValue> roster;
    for (size_t i = 0; i < count; ++i) roster.push_back(Priced(pilots[i], i));
    return roster;
}

void Assign(PlayerFleetConfig& fleet, size_t unit, Row row, size_t index) {
    const Choice choice = ChoiceFor(fleet, unit, row);
    if (!choice.value || index >= choice.count) return;
    if (unit != kBaseUnit) Pilot(fleet, unit).active = 1;
    *choice.value = static_cast<uint8_t>(index);
    SanitizeFleetConfig(fleet);
}

bool IsTradable(Field field, size_t index) {
    if (field != Field::Hull && !IsModuleField(field)) return false;
    return index < CatalogSize(field) && (field == Field::Hull || index != 0);
}

RowValue DescribeItem(Field field, size_t index) {
    if (!IsTradable(field, index)) return {};
    size_t count = 0;
    if (field == Field::Hull) return Priced(GetHullCatalog(count)[index], index);
    return Priced(ModuleCatalog(field, count)[index], index);
}

uint32_t SalePrice(uint32_t cost) {
    return cost == 1 ? 1 : cost / 2;
}

uint32_t StockCost(const Stock& stock) {
    uint32_t total = 0;
    for (const StockItem& item : stock) total += DescribeItem(item.field, item.index).cost * item.count;
    return total;
}

uint32_t TotalCost(const Holdings& holdings) {
    return ComputeFleetCost(holdings.fleet) + StockCost(holdings.stock) + holdings.saleLosses;
}

uint32_t CountInStock(const Stock& stock, Field field, size_t index) {
    for (const StockItem& item : stock) {
        if (item.field == field && item.index == index) return item.count;
    }
    return 0;
}

bool AddToStock(Stock& stock, Field field, size_t index, uint32_t count) {
    if (!IsTradable(field, index) || count == 0) return false;
    const auto existing = FindInStock(stock, field, index);
    if (existing != stock.end()) {
        if (count > kMaxStackCount - existing->count) return false;
        existing->count += count;
        return true;
    }
    if (count > kMaxStackCount) return false;
    const auto position = std::find_if(stock.begin(), stock.end(), [&](const StockItem& item) {
        return std::make_pair(DisplayOrder(item.field), item.index) > std::make_pair(DisplayOrder(field), index);
    });
    stock.insert(position, {field, index, count});
    return true;
}

bool TakeFromStock(Stock& stock, Field field, size_t index) {
    const auto item = FindInStock(stock, field, index);
    if (item == stock.end()) return false;
    if (--item->count == 0) stock.erase(item);
    return true;
}

bool SellFromStock(Holdings& holdings, Field field, size_t index) {
    if (!TakeFromStock(holdings.stock, field, index)) return false;
    holdings.saleLosses += LossOnSale(field, index);
    return true;
}

bool MountFromStock(Holdings& holdings, size_t unit, Row row, size_t index) {
    if (!HasSlot(holdings.fleet, unit, row) || !TakeFromStock(holdings.stock, row.field, index)) return false;
    Unmount(holdings, unit, row);
    Assign(holdings.fleet, unit, row, index);
    return true;
}

void Unmount(Holdings& holdings, size_t unit, Row row) {
    if (!IsModuleField(row.field) || !IsUnitActive(holdings.fleet, unit)) return;
    AddToStock(holdings.stock, row.field, ReadRow(holdings.fleet, unit, row).index);
    Assign(holdings.fleet, unit, row, 0);
}

size_t SuitableSlot(const PlayerFleetConfig& fleet, size_t unit, Field field) {
    size_t firstMatching = kNoSlot;
    for (const Row row : ModuleRows(fleet, unit)) {
        if (row.field != field) continue;
        if (ReadRow(fleet, unit, row).index == 0) return row.slot;
        if (firstMatching == kNoSlot) firstMatching = row.slot;
    }
    return firstMatching;
}

bool FitFromStock(Holdings& holdings, size_t unit, Field field, size_t index) {
    if (field == Field::Hull) return PlaceHullFromStock(holdings, unit, index);
    return MountFromStock(holdings, unit, {field, SuitableSlot(holdings.fleet, unit, field)}, index);
}

bool SwapSlots(PlayerFleetConfig& fleet, size_t unit, Row row, size_t otherUnit, Row otherRow) {
    if (row.field != otherRow.field || !HasSlot(fleet, unit, row) || !HasSlot(fleet, otherUnit, otherRow)) return false;
    const size_t index = ReadRow(fleet, unit, row).index;
    Assign(fleet, unit, row, ReadRow(fleet, otherUnit, otherRow).index);
    Assign(fleet, otherUnit, otherRow, index);
    return true;
}

bool PlaceHullFromStock(Holdings& holdings, size_t unit, size_t hullIndex) {
    if (unit == kBaseUnit || unit >= kUnitCount || !TakeFromStock(holdings.stock, Field::Hull, hullIndex)) return false;
    const PlayerFleetConfig before = holdings.fleet;
    if (IsUnitActive(before, unit)) {
        AddToStock(holdings.stock, Field::Hull, Pilot(before, unit).hullIdx);
    } else {
        StripPilotModules(Pilot(holdings.fleet, unit));
    }
    Assign(holdings.fleet, unit, {Field::Hull, 0}, hullIndex);
    for (const Row row : ModuleRows(before, unit)) {
        if (ReadRow(holdings.fleet, unit, row).index == 0) AddToStock(holdings.stock, row.field, ReadRow(before, unit, row).index);
    }
    return true;
}

void HirePilot(Holdings& holdings, size_t unit, size_t pilotIndex) {
    if (unit == kBaseUnit) {
        Assign(holdings.fleet, unit, {Field::Commander, 0}, pilotIndex);
        return;
    }
    if (!IsUnitActive(holdings.fleet, unit)) TakeHullOrBuyIt(holdings, unit);
    Assign(holdings.fleet, unit, {Field::Pilot, 0}, pilotIndex);
}

void StepSquadPaint(PlayerFleetConfig& fleet, int step) {
    StepRow(fleet, kBaseUnit, {Field::BaseHull, 0}, step);
    const char* faction = GetBaseVariantSpecSafe(fleet.base.hullVariant).factionKey;
    for (PilotSlotLoadout& pilot : fleet.pilots) pilot.skinIdx = FindHullSkinByFaction(pilot.hullIdx, faction);
}

size_t SquadPaint(const PlayerFleetConfig& fleet) {
    const char* faction = GetBaseVariantSpecSafe(fleet.base.hullVariant).factionKey;
    const bool matches = std::all_of(std::begin(fleet.pilots), std::end(fleet.pilots), [faction](const PilotSlotLoadout& pilot) {
        return !pilot.active || pilot.skinIdx == FindHullSkinByFaction(pilot.hullIdx, faction);
    });
    return matches ? fleet.base.hullVariant : kNoSlot;
}

void ToggleUnit(Holdings& holdings, size_t unit) {
    if (unit == kBaseUnit || unit >= kUnitCount) return;
    if (IsUnitActive(holdings.fleet, unit)) {
        StripUnit(holdings, unit);
        AddToStock(holdings.stock, Field::Hull, Pilot(holdings.fleet, unit).hullIdx);
        Pilot(holdings.fleet, unit).active = 0;
    } else {
        TakeHullOrBuyIt(holdings, unit);
    }
    SanitizeFleetConfig(holdings.fleet);
}

void StripUnit(Holdings& holdings, size_t unit) {
    for (const Row row : ModuleRows(holdings.fleet, unit)) Unmount(holdings, unit, row);
}

void AutoEquipUnit(Holdings& holdings, size_t unit, uint32_t budgetCredits) {
    if (!IsUnitActive(holdings.fleet, unit)) return;
    const uint32_t reserved = StockCost(holdings.stock) + holdings.saleLosses;
    uint32_t available = budgetCredits > reserved ? budgetCredits - reserved : 0;
    for (int attempt = 0; attempt < kAutoEquipAttempts; ++attempt) {
        const Holdings equipped = AutoEquipped(holdings, unit, available);
        const uint32_t total = TotalCost(equipped);
        if (total <= budgetCredits) {
            const bool isUpgrade = UnitCost(equipped.fleet, unit) > UnitCost(holdings.fleet, unit);
            if (isUpgrade || TotalCost(holdings) > budgetCredits) holdings = equipped;
            return;
        }
        const uint32_t excess = total - budgetCredits;
        available = available > excess ? available - excess : 0;
    }
}

}
