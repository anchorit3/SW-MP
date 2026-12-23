#pragma once

#include "../game/HangarCatalog.h"
#include <cstdint>

namespace swmp {

constexpr uint16_t kProtocolVersion = 27;

enum class ArenaPreset : uint8_t {
    Fighters4v4      = 0,
    MothershipEscort = 1,
    MissileHeavy4v4  = 2,
    CorvetteClash4v4 = 3,
    CoopPirateWaves  = 4,
    CoopCustomHangar = 5,
    DuelCustomHangar = 6,
    CoopCampaign     = 7,
    Count            = 8,
};

inline ArenaPreset ClampArenaPreset(uint8_t raw) {
    return (raw < static_cast<uint8_t>(ArenaPreset::Count))
        ? static_cast<ArenaPreset>(raw)
        : ArenaPreset::Fighters4v4;
}

inline bool IsCoopPreset(ArenaPreset preset) {
    return preset == ArenaPreset::CoopPirateWaves ||
           preset == ArenaPreset::CoopCustomHangar ||
           preset == ArenaPreset::CoopCampaign;
}

inline bool IsCampaignPreset(ArenaPreset preset) {
    return preset == ArenaPreset::CoopCampaign;
}

inline bool IsCustomHangarPreset(ArenaPreset preset) {
    return preset == ArenaPreset::CoopCustomHangar || preset == ArenaPreset::DuelCustomHangar;
}

inline const char* ArenaPresetLabel(ArenaPreset preset) {
    switch (preset) {
    case ArenaPreset::Fighters4v4:      return "Fighters 4v4 (Light)";
    case ArenaPreset::MothershipEscort: return "Mothership + 4 Fighters";
    case ArenaPreset::MissileHeavy4v4:  return "Missile & Heavy 4v4";
    case ArenaPreset::CorvetteClash4v4: return "Corvette & Capital 4v4";
    case ArenaPreset::CoopPirateWaves:  return "CO-OP: Pirate Waves (Quick)";
    case ArenaPreset::CoopCustomHangar: return "HANGAR CO-OP: Pirate Waves (Base + 6)";
    case ArenaPreset::DuelCustomHangar: return "HANGAR 1v1: Custom Fleet (Base + 6)";
    case ArenaPreset::CoopCampaign:     return "CO-OP CAMPAIGN: Contracts";
    default:                            return "Fighters 4v4 (Light)";
    }
}

enum class MsgType : uint8_t {
    Hello         = 1,
    Chat          = 2,
    SetPause      = 3,
    SyncState     = 4,
    ShipSnapshot  = 5,
    PlayerOrder   = 6,
    SpawnArena    = 7,
    ShipDestroyed = 8,
    WeaponShot    = 9,
    MissileLaunch = 10,
    CoopWave      = 11,
    FleetConfig   = 12,
    HangarBudget  = 13,
    LaunchCustom  = 14,
    MatchReady    = 15,
    LootSpawn     = 16,
    LootPickupReq  = 17,
    LootCollected  = 18,
    UseSpecial     = 19,
    ShipLoadoutSync= 20,
    FlightSync      = 21,
    RescuePodSpawn     = 22,
    RescuePodPickupReq = 23,
    RescuePodPickedUp  = 24,
    RescuePodDestroyed = 25,
    CampaignSaveHeader     = 26,
    CampaignSaveChunk      = 27,
    CampaignLaunchContract = 28,
    CampaignContractResult = 29,
    CampaignClientCredits  = 30,
    MatchLeft              = 31,
    CampaignSpawnWave      = 32,
    RoundPatrolOrder       = 33,
    ShipStanceSync         = 34,
    ShipCombatHudSync      = 35,
    PilotXpSync            = 36,
    PilotPerkSync          = 37,
    StationStockDelta      = 38,
    CampaignSaveSyncAck    = 39,
};

enum class CampaignSyncStatus : uint8_t {
    NotSynced         = 0,
    Synced            = 1,
    ClientNewer       = 2,
    Conflict          = 3,
    DifferentCampaign = 4,
    Error             = 5,
};

enum class StanceKind : uint8_t {
    WingRole     = 1,
    WeaponToggle = 2,
};

enum class OrderType : uint8_t {
    Move   = 1,
    Attack = 2,
    Stop   = 3,
    Escort = 4,
    Dock          = 5,
    Undock        = 6,
    AttackMissile = 7,
    ComeToPortal  = 8,
};

inline bool IsFleet1NetId(uint32_t id) { return id >= 1000u && id < 2000u; }
inline bool IsFleet2NetId(uint32_t id) { return id >= 2000u && id < 3000u; }
inline bool IsPirateWaveNetId(uint32_t id) { return id >= 3000u && id < 4000u; }
inline bool IsBaseMothershipNetId(uint32_t id) { return id == 1001u || id == 2001u; }

#pragma pack(push, 1)
struct MsgHeader {
    MsgType  type;
    uint8_t  reserved;
    uint16_t version;
};

struct MsgMatchLeft {
    MsgHeader hdr;
};

struct MsgHello {
    MsgHeader hdr;
    char      playerName[32];
    char      swMpVersion[24];
    char      dx12Version[24];
};

struct MsgChat {
    MsgHeader hdr;
    char      sender[32];
    char      text[192];
};

struct MsgSetPause {
    MsgHeader hdr;
    int32_t   mode; // 0=Paused, 1=1x, 2=2x, 3=4x
    char      sender[32];
};

struct MsgSyncState {
    MsgHeader hdr;
    uint8_t   enabled;
    char      sender[32];
};

struct ShipStateEntry {
    uint32_t entityId;
    float    pos[3];
    float    quat[4];
    float    curHP;
    float    curShield;
    uint8_t  flags; // bit 0: bDead, bit 1: hasShield, bit 2: bDocked
};

struct MsgShipSnapshotHeader {
    MsgHeader hdr;
    uint32_t  tickSeq;
    uint16_t  count;
    uint16_t  reserved;
};

struct MsgPlayerOrder {
    MsgHeader hdr;
    OrderType orderType;
    uint8_t   reserved[3];
    uint32_t  shipId;
    uint32_t  targetId;
    float     destPos[3];
    uint32_t  moveFlags;
};

struct MsgSpawnArena {
    MsgHeader   hdr;
    uint32_t    arenaSeq;
    ArenaPreset preset;
    uint8_t     reserved[3];
    float       center[3];
    char        sender[32];
};

struct MsgShipDestroyed {
    MsgHeader hdr;
    uint32_t  netId;
};

struct MsgWeaponShot {
    MsgHeader hdr;
    uint32_t  shooterNetId;
    float     pos[3];
    float     quat[4];
    float     dir[3];
    uint32_t  arg2;
    uint32_t  arg3;
    uint32_t  shotClass;
    uint32_t  visualIdx;
    uint32_t  arg6;
    float     damage;
};

struct MsgMissileLaunch {
    MsgHeader hdr;
    uint32_t  ownerNetId;
    uint32_t  targetNetId;
    float     pos[3];
    float     quat[4];
    float     initSpeed;
    uint32_t  extraParam;
    char      rocketName[48];
    char      guidanceName[48];
    char      warheadName[48];
};

struct MsgCoopWave {
    MsgHeader hdr;
    uint32_t  arenaSeq;
    uint32_t  waveNum;
    float     center[3];
};

struct MsgFleetConfig {
    MsgHeader         hdr;
    PlayerFleetConfig fleet;
    uint8_t           isReady;
    uint8_t           reserved[3];
    char              playerName[32];
};

struct MsgHangarBudget {
    MsgHeader   hdr;
    uint32_t    budgetCredits;
    ArenaPreset selectedCustomMode;
    uint8_t     reserved[3];
    char        selectedContractId[32];
};

struct MsgLaunchCustom {
    MsgHeader         hdr;
    uint32_t          arenaSeq;
    ArenaPreset       preset;
    uint8_t           reserved[3];
    float             center[3];
    PlayerFleetConfig p1Fleet;
    PlayerFleetConfig p2Fleet;
    char              sender[32];
};

struct MsgMatchReady {
    MsgHeader hdr;
    uint8_t   mapLoaded;
    uint8_t   reserved[3];
};

struct MsgLootSpawn {
    MsgHeader hdr;
    uint32_t  lootId;
    float     pos[3];
    uint32_t  creditValue;
    char      moduleName[48];
};

struct MsgLootPickupReq {
    MsgHeader hdr;
    uint32_t  lootId;
    uint32_t  collectorNetId;
};

struct MsgLootCollected {
    MsgHeader hdr;
    uint32_t  lootId;
    uint32_t  collectorNetId;
    uint32_t  creditValue;
    char      moduleName[48];
};

struct MsgUseSpecial {
    MsgHeader hdr;
    uint32_t  casterNetId;
    uint32_t  targetNetId; // 0 for SimpleSpecialAction
    uint32_t  actionType;  // BaseSpecialAction::vtbl[5]() (+0x14)
    uint8_t   isComplex;   // 1 = ComplexSpecialAction(target), 0 = SimpleSpecialAction()
    uint8_t   reserved[3];
};

constexpr size_t kMaxSyncedModulesPerShip = 20;
constexpr uint8_t kLoadoutFlagDocked  = 0x01;
constexpr uint8_t kLoadoutFlagRemoved = 0x02;

struct MsgShipLoadoutSync {
    MsgHeader hdr;
    uint32_t  shipNetId;
    uint8_t   moduleCount;
    uint8_t   flags;
    uint8_t   reserved[2];
    char      hullTemplate[32];
    char      pilotId[32];
    char      modules[kMaxSyncedModulesPerShip][32];
};

constexpr size_t kMaxStationStockDeltas = 24;

struct StationStockDeltaEntry {
    char    itemName[32];
    int16_t countDelta;
    uint8_t isShip;
    uint8_t reserved;
};

struct MsgStationStockDelta {
    MsgHeader hdr;
    uint8_t   entryCount;
    uint8_t   reserved[3];
    StationStockDeltaEntry entries[kMaxStationStockDeltas];
};

constexpr size_t kMaxSyncedFlightMembers = 8;

struct MsgFlightSync {
    MsgHeader hdr;
    uint8_t   memberCount;
    uint8_t   reserved[3];
    uint32_t  memberNetIds[kMaxSyncedFlightMembers];
};

struct MsgRescuePodSpawn {
    MsgHeader hdr;
    uint32_t  podNetId;
    uint8_t   ownerTeam; // 1 = Host (P1), 2 = Client (P2)
    uint8_t   reserved[3];
    float     pos[3];
    char      pilotId[48];
};

struct MsgRescuePodPickupReq {
    MsgHeader hdr;
    uint32_t  podNetId;
    uint32_t  collectorNetId;
};

struct MsgRescuePodPickedUp {
    MsgHeader hdr;
    uint32_t  podNetId;
    uint32_t  collectorNetId;
    char      pilotId[48];
};

struct MsgRescuePodDestroyed {
    MsgHeader hdr;
    uint32_t  podNetId;
    char      pilotId[48];
};

struct MsgCampaignSaveHeader {
    MsgHeader hdr;
    uint32_t  revision;
    uint32_t  lastSyncedRevision;
    uint64_t  contentHash;
    uint32_t  totalBytes;
    char      campaignId[48];
};

constexpr size_t kCampaignSaveChunkMaxBytes = 960;

struct MsgCampaignSaveChunk {
    MsgHeader hdr;
    uint32_t  revision;
    uint16_t  chunkIndex;
    uint16_t  chunkCount;
    uint16_t  payloadLen;
    uint8_t   reserved[2];
    char      data[kCampaignSaveChunkMaxBytes];
};

struct MsgCampaignLaunchContract {
    MsgHeader hdr;
    uint32_t  revision;
    uint64_t  contentHash;
    char      contractId[48];
    char      levelName[48];
};

struct MsgCampaignContractResult {
    MsgHeader hdr;
    uint8_t   victory;
    uint8_t   reserved[3];
    uint32_t  newRevision;
    int32_t   rewardEach;
    char      contractId[48];
};

struct MsgCampaignClientCredits {
    MsgHeader hdr;
    int32_t   credits;
};

struct MsgCampaignSpawnWave {
    MsgHeader hdr;
    uint32_t  waveIndex;
    char      contractId[48];
};

struct MsgCampaignSaveSyncAck {
    MsgHeader          hdr;
    CampaignSyncStatus status;
    uint8_t            reserved[3];
    uint32_t           clientRevision;
    uint64_t           clientHash;
};

constexpr uint8_t kMaxPatrolWaypoints = 16;

struct MsgRoundPatrolOrder {
    MsgHeader hdr;
    uint32_t  shipId;
    uint32_t  param2;
    uint32_t  param3;
    uint8_t   waypointCount;
    uint8_t   reserved[3];
    float     waypoints[kMaxPatrolWaypoints][3];
};

struct MsgShipStanceSync {
    MsgHeader  hdr;
    StanceKind kind;
    uint8_t    slotIndex;
    uint8_t    reserved[2];
    uint32_t   shipId;
    int32_t    value;
};

constexpr uint8_t kMaxSyncedRocketSlots = 6;
constexpr uint8_t kMaxSyncedSpecials    = 8;

struct RocketAmmoEntry {
    uint8_t slotIndex;
    uint8_t reserved;
    int16_t ammoCount;
};

struct SpecialStateEntry {
    uint32_t actionType;
    int32_t  charges;
    float    cooldown;
};

struct MsgShipCombatHudSync {
    MsgHeader         hdr;
    uint32_t          shipId;
    uint8_t           rocketCount;
    uint8_t           specialCount;
    uint8_t           reserved[2];
    RocketAmmoEntry   rockets[kMaxSyncedRocketSlots];
    SpecialStateEntry specials[kMaxSyncedSpecials];
};

struct MsgPilotXpSync {
    MsgHeader hdr;
    uint32_t  shipId;
    float     xp;
};

struct MsgPilotPerkSync {
    MsgHeader hdr;
    uint32_t  shipId;
    uint8_t   isActive;
    uint8_t   isUnlearn;
    uint8_t   reserved[2];
    char      perkName[48];
};

#pragma pack(pop)

static_assert(sizeof(MsgRoundPatrolOrder) == sizeof(MsgHeader) + 16 + kMaxPatrolWaypoints * 12,
              "MsgRoundPatrolOrder packed layout");
static_assert(sizeof(MsgShipStanceSync) == sizeof(MsgHeader) + 12,
              "MsgShipStanceSync packed layout");
static_assert(sizeof(MsgShipCombatHudSync) == sizeof(MsgHeader) + 8 + kMaxSyncedRocketSlots * 4 + kMaxSyncedSpecials * 12,
              "MsgShipCombatHudSync packed layout");
static_assert(sizeof(MsgPilotXpSync) == sizeof(MsgHeader) + 8,
              "MsgPilotXpSync packed layout");
static_assert(sizeof(MsgPilotPerkSync) == sizeof(MsgHeader) + 56,
              "MsgPilotPerkSync packed layout");

static_assert(sizeof(MsgCampaignSpawnWave) == sizeof(MsgHeader) + sizeof(uint32_t) + 48,
              "MsgCampaignSpawnWave packed layout");
static_assert(sizeof(MsgCampaignSaveSyncAck) == sizeof(MsgHeader) + 16,
              "MsgCampaignSaveSyncAck packed layout");

static_assert(sizeof(MsgLaunchCustom) < 1024, "MsgLaunchCustom should stay compact");

inline const char* PauseModeLabel(int32_t mode) {
    switch (mode) {
    case 0:  return "PAUSED";
    case 1:  return "1x";
    case 2:  return "2x";
    case 3:  return "4x";
    default: return "?";
    }
}

} // namespace swmp
