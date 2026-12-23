#pragma once

#include "../net/Protocol.h"
#include "../net/ShopSync.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace swmp {

enum class CoopScenarioEvent : uint8_t {
    IntroBriefing = 0,
    Wave1Start    = 1,
    Wave2Start    = 2,
    Wave3Start    = 3,
    Wave4Start    = 4,
    Wave5Start    = 5,
    WaveCleared   = 6,
    Victory       = 7,
    Defeat        = 8,
};

struct LiveShipState {
    uint32_t entityId = 0;
    float    pos[3] = { 0.0f, 0.0f, 0.0f };
    float    quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    float    curHP = 0.0f;
    float    curShield = 0.0f;
    bool     hasShield = false;
    bool     bDead = false;
    bool     bDocked = false;
};

struct LiveLootContainer {
    void*    ptr = nullptr;
    float    pos[3] = { 0.0f, 0.0f, 0.0f };
    uint32_t nativeCost = 0;
    char     moduleName[48] = {};
};

class MpHooks {
public:
    static bool Install();
    static void Uninstall();
    static bool IsInstalled();

    static bool ApplyRemotePause(int32_t mode, const char* actorName = nullptr);
    static void RestorePauseHudLabels();
    static void ShowInGameMessage(const std::string& utf8Text, float durationSec = 7.0f);
    static uint32_t CleanupStaleLevelEffects();
    static int32_t GetCurrentPauseMode();
    static uint32_t CountLiveCarcasses();

    static void CollectShipStates(std::vector<LiveShipState>& outStates, bool arenaOnly);
    static void BuildEntityMap(std::unordered_map<uint32_t, void*>& outMap, bool arenaOnly);
    static bool ReadShipTransform(void* carcass, float outPos[3], float outQuat[4]);
    static void ApplyShipTransformAndHp(void* carcass, const float pos[3], const float quat[4],
                                        float curHP, float curShield, bool hasShield, bool remoteDead);
    static bool KillShipNative(void* carcass);
    static bool IsShipDocked(void* carcass);
    static bool ForceDockShipNative(uint32_t shipNetId, void* ship, bool silent = true);
    static bool ForceUndockShipNative(uint32_t shipNetId, void* ship);
    static void UpdateDockedShipVitals(void* carcass, float curHP, float curShield, bool hasShield);
    static bool ExecuteRemoteOrder(void* ship, OrderType orderType, void* targetShip, const float destPos[3], uint32_t moveFlags);
    static bool ExecuteRemoteRoundPatrol(void* ship, const MsgRoundPatrolOrder& msg);
    static bool ApplyRemoteWingRole(void* ship, int32_t role);
    static bool ApplyRemoteWeaponToggle(void* ship, uint8_t slotIndex, bool enabled);
    static bool CollectShipCombatHudState(void* ship, uint32_t shipId, MsgShipCombatHudSync& outMsg);
    static bool ApplyRemoteShipCombatHudState(void* ship, const MsgShipCombatHudSync& msg);
    static bool ReplayWeaponShot(const MsgWeaponShot& msg, void* localShooterShip);
    static bool ReplayMissileLaunch(const MsgMissileLaunch& msg, void* localOwnerShip, void* localTargetShip);
    static bool ExecuteRemoteSpecial(void* casterShip, void* targetShip, uint32_t actionType, bool isComplex, bool isClientReplay);

    static bool RunLuaString(const char* luaCode);
    static bool SpawnSkirmishArena(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3]);
    static bool SpawnCustomMatch(uint32_t arenaSeq, ArenaPreset preset, bool isHost, const float center[3],
                                 const PlayerFleetConfig& p1Fleet, const PlayerFleetConfig& p2Fleet);
    static bool SpawnCoopPirateWave(uint32_t arenaSeq, uint32_t waveNum, bool isHost, const float center[3]);
    static bool TriggerCoopScenarioEvent(CoopScenarioEvent evt, uint32_t waveNum = 0, uint8_t lostBaseMask = 0);
    static bool ShowMatchEndDialog(uint8_t outcome, uint8_t lostBaseMask, uint32_t waveNum, uint32_t maxWaves,
                                   int32_t creditsEarned, bool isCoop, bool isDraw = false);
    static void ResetMatchEndDialogFlag();
    static bool LoadEmptyArenaLevel();
    static bool IsEmptyArenaMapLoaded();
    // In-game lobby (menu mode): the arena level must be loaded before a match can spawn.
    static bool ArenaMapExpected();   // arena map loaded, or will be loaded for a menu launch
    static bool MenuLaunchSpawnGate(); // true when spawning is allowed (requests the level load if needed)
    static bool IsArenaReadyForSpawn();

    static void  CollectLiveLootContainers(std::vector<LiveLootContainer>& outLoot);
    static void* SpawnSyncedLootContainer(const char* moduleName, const float pos[3]);
    static bool  RemoveLootContainer(void* containerPtr);

    static void  SetPlayerCreditsNative(uint32_t credits);
    static void  AddPlayerCreditsNative(int32_t delta);
    static bool  CollectShipModules(uint32_t shipNetId, std::vector<std::string>& outModules);
    static bool  ApplyRemoteShipModules(uint32_t shipNetId, const std::vector<std::string>& modules);
    static void  ReconcileLocalHangarShips(bool isHost);
    static bool  CollectShipLoadout(uint32_t shipNetId, std::string& outHull, std::string& outPilotId,
                                    bool& outDocked, std::vector<std::string>& outModules);
    static bool  ApplyRemoteShipLoadout(uint32_t shipNetId, const std::string& hullTemplate,
                                        const std::string& pilotId, bool isDocked, bool removed,
                                        const std::vector<std::string>& modules);
    static void  SnapshotStationStock();
    static std::vector<StationStockDelta> ConsumeLocalShopStockDeltas();
    static bool  ApplyRemoteStationStockDelta(const std::vector<StationStockDelta>& deltas);
    static void  ResetDockingStationState();
    static void  SetCoopRadarSharing(bool enabled);

    static bool IsFlightLeader(void* ship);
    static bool CollectFlightMembers(uint32_t anyMemberNetId, std::vector<uint32_t>& outMemberNetIds);
    static bool ApplyRemoteFlightGroup(const std::vector<uint32_t>& memberNetIds);
};

} // namespace swmp
