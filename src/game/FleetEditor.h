#pragma once

#include "HangarCatalog.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace swmp::fleet {

constexpr size_t kBaseUnit = 0;
constexpr size_t kUnitCount = 1 + kMaxPilotSlots;
constexpr size_t kMaxRows = 12;

enum class Field : uint8_t {
    Commander,
    BaseHull,
    Pilot,
    PilotVariant,
    Hull,
    Skin,
    Turret,
    BaseSystem,
    BigGun,
    SmallGun,
    Rocket,
    System,
};

struct Row {
    Field  field;
    size_t slot;
};

struct RowValue {
    std::string xmlName;
    std::string displayName;
    uint32_t    cost = 0;
    size_t      index = 0;
};

bool IsUnitActive(const PlayerFleetConfig& fleet, size_t unit);
uint32_t UnitCost(const PlayerFleetConfig& fleet, size_t unit);
std::vector<Row> RowsForUnit(const PlayerFleetConfig& fleet, size_t unit);
RowValue ReadRow(const PlayerFleetConfig& fleet, size_t unit, Row row);
void StepRow(PlayerFleetConfig& fleet, size_t unit, Row row, int step);
enum class Category : uint8_t { All, Hulls, Guns, Rockets, Systems };

struct ShopItem {
    Field    field;
    RowValue value;
};

constexpr size_t kNoSlot = static_cast<size_t>(-1);

bool IsModuleField(Field field);
Category CategoryOf(Field field);
std::vector<Row> ModuleRows(const PlayerFleetConfig& fleet, size_t unit);
std::vector<ShopItem> ShopItems(const PlayerFleetConfig& fleet, size_t unit, Category category);
std::vector<RowValue> PilotRoster(size_t unit);
void Assign(PlayerFleetConfig& fleet, size_t unit, Row row, size_t index);
size_t InstallSlot(const PlayerFleetConfig& fleet, size_t unit, Field field, size_t preferredSlot);
uint32_t CostAfterPurchase(const PlayerFleetConfig& fleet, size_t unit, const ShopItem& item, size_t preferredSlot);
void Purchase(PlayerFleetConfig& fleet, size_t unit, const ShopItem& item, size_t preferredSlot);
void ToggleUnit(PlayerFleetConfig& fleet, size_t unit);
void AutoEquipUnit(PlayerFleetConfig& fleet, size_t unit, uint32_t budgetCredits);
void StripUnit(PlayerFleetConfig& fleet, size_t unit);

}
