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
