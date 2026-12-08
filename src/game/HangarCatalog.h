#pragma once

#include <cstddef>
#include <cstdint>

namespace swmp {

constexpr size_t   kMaxPilotSlots        = 6;
constexpr size_t   kMaxBaseTurrets       = 4;
constexpr size_t   kMaxBaseSystems       = 5;
constexpr size_t   kMaxFighterSlots      = 4;
constexpr size_t   kMaxBaseVariants      = 9;
constexpr size_t   kMaxHullSkins         = 8;
constexpr uint32_t kDefaultBudgetCredits = 200000u;
constexpr uint32_t kMinBudgetCredits     = 25000u;
constexpr uint32_t kMaxBudgetCredits     = 10000000u;
constexpr uint32_t kBudgetPresets[]      = {
    100000u, 200000u, 350000u, 600000u, 1000000u,
    1500000u, 2500000u, 4000000u, 6000000u, 10000000u
};
constexpr size_t   kBudgetPresetCount    = sizeof(kBudgetPresets) / sizeof(kBudgetPresets[0]);

struct BaseVariantSpec {
    const char* xmlName;
    const char* displayName;
    const char* locKey;
    const char* factionKey;
    const char* basePilotXml;
};

struct HullSkinSpec {
    const char* xmlName;
    const char* factionKey;
    const char* displayName;
};

struct HullSpec {
    const char* xmlName;
    const char* displayName;
    uint32_t    cost;
    uint16_t    hp;
    uint16_t    shield;
    uint8_t     bigGuns;
    uint8_t     smallGuns;
    uint8_t     rockets;
    uint8_t     systems;
};

struct ModuleSpec {
    const char* xmlName;
    const char* displayName;
    uint32_t    cost;
};

struct PilotSpec {
    const char* xmlName;
    const char* displayName;
    const char* role;
    uint32_t    cost;
};

#pragma pack(push, 1)
struct BaseLoadout {
    uint8_t pilotIdx;
    uint8_t hullVariant;
    uint8_t pilotVariant;
    uint8_t turrets[kMaxBaseTurrets];
    uint8_t systems[kMaxBaseSystems];
};

struct PilotSlotLoadout {
    uint8_t active;
    uint8_t pilotIdx;
    uint8_t hullIdx;
    uint8_t skinIdx;
    uint8_t pilotVariant;
    uint8_t bigGuns[kMaxFighterSlots];
    uint8_t smallGuns[kMaxFighterSlots];
    uint8_t rockets[kMaxFighterSlots];
    uint8_t systems[kMaxFighterSlots];
};

struct PlayerFleetConfig {
    BaseLoadout      base;
    PilotSlotLoadout pilots[kMaxPilotSlots];
};
#pragma pack(pop)

// Catalog table accessors (index 0 in ModuleSpec tables is "[Empty]")
const BaseVariantSpec* GetBaseVariantCatalog(size_t& outCount);
const HullSpec*        GetHullCatalog(size_t& outCount);
const ModuleSpec*      GetBigGunCatalog(size_t& outCount);
const ModuleSpec*      GetSmallGunCatalog(size_t& outCount);
const ModuleSpec*      GetRocketCatalog(size_t& outCount);
const ModuleSpec*      GetTurretCatalog(size_t& outCount);
const ModuleSpec*      GetFighterSystemCatalog(size_t& outCount);
const ModuleSpec*      GetBaseSystemCatalog(size_t& outCount);
const PilotSpec*       GetBasePilotCatalog(size_t& outCount);
const PilotSpec*       GetFighterPilotCatalog(size_t& outCount);
const HullSkinSpec*    GetHullSkins(uint8_t hullIdx, size_t& outCount);

// Safe clamped lookups
const BaseVariantSpec& GetBaseVariantSpecSafe(uint8_t variantIdx);
const HullSpec&        GetHullSpecSafe(uint8_t idx);
const ModuleSpec&      GetBigGunSpecSafe(uint8_t idx);
const ModuleSpec&      GetSmallGunSpecSafe(uint8_t idx);
const ModuleSpec&      GetRocketSpecSafe(uint8_t idx);
const ModuleSpec&      GetTurretSpecSafe(uint8_t idx);
const ModuleSpec&      GetFighterSystemSpecSafe(uint8_t idx);
const ModuleSpec&      GetBaseSystemSpecSafe(uint8_t idx);
const PilotSpec&       GetBasePilotSpecSafe(uint8_t idx);
const PilotSpec&       GetFighterPilotSpecSafe(uint8_t idx);

const char* ResolveHullSkinXmlName(uint8_t hullIdx, uint8_t skinIdx);
uint8_t     FindHullSkinByFaction(uint8_t hullIdx, const char* factionKey);
uint8_t     FindBaseVariantByFaction(const char* factionKey);
bool        PilotHasAltVariant(const char* pilotXmlName);
const char* ResolvePilotVariantXmlName(const char* pilotXmlName, uint8_t variant);

void SanitizeFleetConfig(PlayerFleetConfig& cfg);
uint32_t ComputeBaseModulesCost(const BaseLoadout& base);
uint32_t ComputeBaseCost(const BaseLoadout& base);
uint32_t ComputePilotModulesCost(const PilotSlotLoadout& slot);
uint32_t ComputePilotSlotCost(const PilotSlotLoadout& slot);
uint32_t ComputeFleetCost(const PlayerFleetConfig& cfg);
uint8_t  CountActivePilots(const PlayerFleetConfig& cfg);

void StripBaseModules(BaseLoadout& base);
void StripPilotModules(PilotSlotLoadout& slot);
uint32_t ComputeAutoEquipBudgetForBase(const PlayerFleetConfig& cfg, uint32_t totalBudgetCredits);
uint32_t ComputeAutoEquipBudgetForPilot(const PlayerFleetConfig& cfg, size_t pilotSlotIdx, uint32_t totalBudgetCredits);
void AutoEquipPilotSlot(PilotSlotLoadout& slot, uint32_t approxTierCredits);
void AutoEquipBaseLoadout(BaseLoadout& base, uint32_t approxTierCredits);
void ApplySquadFactionSkin(PlayerFleetConfig& cfg, const char* factionKey);
void ApplySquadPilotVariant(PlayerFleetConfig& cfg, uint8_t variant);
PlayerFleetConfig MakeStarterFleet(uint32_t budgetCredits, bool isClientDefault = false);
uint32_t LookupSalvageCreditValue(const char* xmlName);

} // namespace swmp
