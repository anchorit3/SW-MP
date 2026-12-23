#include "FleetEditor.h"

namespace swmp::fleet {

namespace {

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

std::vector<ShopItem> ShopItems(const PlayerFleetConfig& fleet, size_t unit, Category category) {
    std::vector<ShopItem> items;
    const auto wanted = [category](Field field) { return category == Category::All || category == CategoryOf(field); };
    const auto append = [&](Field field, const auto* catalog, size_t first, size_t count) {
        for (size_t i = first; i < count; ++i) items.push_back({field, Priced(catalog[i], i)});
    };

    if (unit != kBaseUnit && wanted(Field::Hull)) {
        size_t count = 0;
        const HullSpec* hulls = GetHullCatalog(count);
        append(Field::Hull, hulls, 0, count);
    }

    Field previous = Field::Hull;
    for (const Row row : ModuleRows(fleet, unit)) {
        if (row.field == previous || !wanted(row.field)) continue;
        previous = row.field;
        size_t count = 0;
        const ModuleSpec* modules = ModuleCatalog(row.field, count);
        append(row.field, modules, 1, count);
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

size_t InstallSlot(const PlayerFleetConfig& fleet, size_t unit, Field field, size_t preferredSlot) {
    if (!IsModuleField(field)) return 0;
    size_t firstMatching = kNoSlot;
    size_t firstFree = kNoSlot;
    for (const Row row : ModuleRows(fleet, unit)) {
        if (row.field != field) continue;
        if (row.slot == preferredSlot) return preferredSlot;
        if (firstMatching == kNoSlot) firstMatching = row.slot;
        if (firstFree == kNoSlot && ReadRow(fleet, unit, row).index == 0) firstFree = row.slot;
    }
    return firstFree != kNoSlot ? firstFree : firstMatching;
}

void Purchase(PlayerFleetConfig& fleet, size_t unit, const ShopItem& item, size_t preferredSlot) {
    const size_t slot = InstallSlot(fleet, unit, item.field, preferredSlot);
    if (slot != kNoSlot) Assign(fleet, unit, {item.field, slot}, item.value.index);
}

uint32_t CostAfterPurchase(const PlayerFleetConfig& fleet, size_t unit, const ShopItem& item, size_t preferredSlot) {
    PlayerFleetConfig after = fleet;
    Purchase(after, unit, item, preferredSlot);
    return ComputeFleetCost(after);
}

void ToggleUnit(PlayerFleetConfig& fleet, size_t unit) {
    if (unit == kBaseUnit || unit >= kUnitCount) return;
    Pilot(fleet, unit).active ^= 1;
    SanitizeFleetConfig(fleet);
}

void AutoEquipUnit(PlayerFleetConfig& fleet, size_t unit, uint32_t budgetCredits) {
    if (!IsUnitActive(fleet, unit)) return;
    if (unit == kBaseUnit) {
        AutoEquipBaseLoadout(fleet.base, ComputeAutoEquipBudgetForBase(fleet, budgetCredits));
    } else {
        AutoEquipPilotSlot(Pilot(fleet, unit), ComputeAutoEquipBudgetForPilot(fleet, unit - 1, budgetCredits));
    }
    SanitizeFleetConfig(fleet);
}

void StripUnit(PlayerFleetConfig& fleet, size_t unit) {
    if (!IsUnitActive(fleet, unit)) return;
    if (unit == kBaseUnit) {
        StripBaseModules(fleet.base);
    } else {
        StripPilotModules(Pilot(fleet, unit));
    }
}

}
