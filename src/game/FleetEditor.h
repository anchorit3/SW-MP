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
constexpr uint32_t kMaxStackCount = 999;

struct StockItem {
    Field    field;
    size_t   index;
    uint32_t count;
};

using Stock = std::vector<StockItem>;

struct Holdings {
    PlayerFleetConfig fleet{};
    Stock             stock;
    uint32_t          saleLosses = 0;
};

bool IsModuleField(Field field);
Category CategoryOf(Field field);
std::vector<Row> ModuleRows(const PlayerFleetConfig& fleet, size_t unit);
std::vector<ShopItem> ShopItems(Category category);
std::vector<RowValue> PilotRoster(size_t unit);
void Assign(PlayerFleetConfig& fleet, size_t unit, Row row, size_t index);

bool IsTradable(Field field, size_t index);
RowValue DescribeItem(Field field, size_t index);
uint32_t SalePrice(uint32_t cost);
uint32_t StockCost(const Stock& stock);
uint32_t TotalCost(const Holdings& holdings);
uint32_t CountInStock(const Stock& stock, Field field, size_t index);
bool AddToStock(Stock& stock, Field field, size_t index, uint32_t count = 1);
bool TakeFromStock(Stock& stock, Field field, size_t index);

bool SellFromStock(Holdings& holdings, Field field, size_t index);
bool MountFromStock(Holdings& holdings, size_t unit, Row row, size_t index);
void Unmount(Holdings& holdings, size_t unit, Row row);
bool FitFromStock(Holdings& holdings, size_t unit, Field field, size_t index);
bool SwapSlots(PlayerFleetConfig& fleet, size_t unit, Row row, size_t otherUnit, Row otherRow);
size_t SuitableSlot(const PlayerFleetConfig& fleet, size_t unit, Field field);
bool PlaceHullFromStock(Holdings& holdings, size_t unit, size_t hullIndex);
void HirePilot(Holdings& holdings, size_t unit, size_t pilotIndex);
void StepSquadPaint(PlayerFleetConfig& fleet, int step);
size_t SquadPaint(const PlayerFleetConfig& fleet);
void ToggleUnit(Holdings& holdings, size_t unit);
void StripUnit(Holdings& holdings, size_t unit);
void AutoEquipUnit(Holdings& holdings, size_t unit, uint32_t budgetCredits);

}
