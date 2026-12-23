#pragma once

#include "Protocol.h"
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

struct SessionSnapshot {
    bool        isActive = false;
    bool        isHost = false;
    bool        isConnected = false;
    bool        syncEnabled = false;
    bool        arenaMode = false;
    bool        coopMode = false;
    uint32_t    arenaSeq = 0;
    ArenaPreset arenaPreset = ArenaPreset::Fighters4v4;
    uint32_t    coopWave = 0;
    uint32_t    coopMaxWaves = 3;
    uint32_t    peerCount = 0;
    uint32_t    rttMs = 0;
    int32_t     pauseMode = -1;
    uint32_t    liveCarcasses = 0;
    uint32_t    syncedShipCount = 0;
    uint32_t    p1Alive = 0;
    uint32_t    p2Alive = 0;
    uint32_t    basesAlive = 0;
    uint32_t    piratesAlive = 0;
    uint32_t    p1Wins = 0;
    uint32_t    p2Wins = 0;
    uint64_t    ordersForwarded = 0;
    uint64_t    shotsSynced = 0;
    std::string playerName;
    std::string targetIp;
    uint16_t    port = 27015;
    std::string lastPauseBy;
    std::string pauseBanner;
    std::string matchBanner;
    uint64_t    logRevision = 0;
    std::vector<std::string> recentLogs;

    // Hangar / Shop / Ready Check
    uint32_t    budgetCredits = kDefaultBudgetCredits;
    uint32_t    localSpent = 0;
    uint32_t    remoteSpent = 0;
    uint8_t     localActivePilots = 0;
    uint8_t     remoteActivePilots = 0;
    bool        localReady = false;
    bool        remoteReady = false;
    bool        hasRemoteFleet = false;
    ArenaPreset customMode = ArenaPreset::CoopCustomHangar;
    std::string selectedContractId;
    CampaignSyncStatus campaignSyncStatus = CampaignSyncStatus::NotSynced;
    std::string remotePlayerName;
    std::string remoteVersion;
    bool        protocolMismatch = false;
    bool        partnerLeftMatch = false;
    bool        partnerDisconnected = false;
    std::vector<std::string> chat;
    uint64_t    hangarRevision = 0;
};

class MpSession {
public:
    static void InitFromEnv();
    static void Shutdown();

    // Called from LobbyWindow / HangarWindow UI thread
    static void RequestHost(const std::string& playerName, uint16_t port);
    static void RequestConnect(const std::string& playerName, const std::string& ip, uint16_t port);
    static void RequestDisconnect();
    static void LeaveMatch();
    static bool ConsumeMatchAborted();
    static void RequestSendChat(const std::string& text);
    static void RequestSetPause(int32_t mode);
    static void RequestToggleSync(bool enabled);
    static void RequestSpawnArena(ArenaPreset preset);

    // Hangar & Ready Check
    static PlayerFleetConfig GetLocalFleetConfig();
    static PlayerFleetConfig GetRemoteFleetConfig();
    static void UpdateLocalFleetConfig(const PlayerFleetConfig& cfg);
    static void RequestSetReady(bool ready);
    static void RequestSetBudget(uint32_t budgetCredits, ArenaPreset customMode);
    static void RequestSetCampaignContract(const std::string& contractId);
    static void RequestLaunchCustomMatch(ArenaPreset customMode);
    static void RequestLaunchCampaignContract(const std::string& contractId);
    static void BeginCampaignContractSession(bool isHost);
    static void MarkCampaignContractFinished();

    // Fast lock-free checks for game hooks
    static bool IsClientSyncActive();
    static bool IsHostSyncActive();
    static bool IsArenaModeActive();
    static bool IsConnectedAtomic();
    static bool ShouldSuppressClientDamage();
    static bool IsHeadlessMatch();
    static bool IsHeadlessMatchEnded();
    static void FlushHeadlessResult();

    // Called from StarWolves.exe main thread hooks
    static bool OnLocalPauseRequested(int32_t mode, int32_t& outTargetMode, std::string& outActor);
    static void OnLocalClientOrder(OrderType type, uint32_t shipId, uint32_t targetId, const float destPos[3], uint32_t moveFlags);
    static void OnHostOrderExecuted(OrderType type, uint32_t shipId, uint32_t targetId, const float destPos[3], uint32_t moveFlags);
    static void OnLocalClientRoundPatrol(const MsgRoundPatrolOrder& msg);
    static void OnHostRoundPatrolExecuted(const MsgRoundPatrolOrder& msg);
    static void OnLocalShipStanceChanged(StanceKind kind, uint32_t shipId, uint8_t slotIndex, int32_t value);
    static void OnHostShipDestroyed(uint32_t netId);
    static void OnHostWeaponShot(const MsgWeaponShot& msg);
    static void OnHostMissileLaunch(const MsgMissileLaunch& msg);
    static void OnLocalClientSpecial(uint32_t casterNetId, uint32_t targetNetId, uint32_t actionType, bool isComplex);
    static void OnHostSpecialExecuted(uint32_t casterNetId, uint32_t targetNetId, uint32_t actionType, bool isComplex);
    static void OnLocalHangarClosed(bool wasDockedAtShop = false);
    static void TickOnGameThread();
    
    static void OnLocalFlightChanged(const std::vector<uint32_t>& memberNetIds);

    // Rescue Pod sync (Spike 2)
    static void OnHostRescuePodSpawned(uint32_t podNetId, uint8_t ownerTeam, const float pos[3], const char* pilotId);
    static void OnClientRescuePodPickupReq(uint32_t podNetId, uint32_t collectorNetId);
    static void OnHostRescuePodPickedUp(uint32_t podNetId, uint32_t collectorNetId, const char* pilotId);
    static void OnHostRescuePodDestroyed(uint32_t podNetId, const char* pilotId);

    // Co-op campaign save & contract sync (Step 3 MVP)
    static void SendCampaignSaveHeader(const MsgCampaignSaveHeader& msg);
    static void SendCampaignSaveBlob(uint32_t revision, const std::string& serializedSave);
    static void SendCampaignSaveSyncAck(CampaignSyncStatus status, uint32_t clientRevision, uint64_t clientHash);
    static void SetLocalCampaignSyncStatus(CampaignSyncStatus status);
    static void SendCampaignLaunchContract(const char* contractId, const char* levelName, uint32_t revision, uint64_t contentHash);
    static void SendCampaignContractResult(bool victory, uint32_t newRevision, int32_t rewardEach, const char* contractId);
    static void SendCampaignSpawnWave(const char* contractId, uint32_t waveIndex);
    static void SendCampaignClientCredits(int32_t credits);
    static void ResetEntityTrackingForNewLevel();

    static SessionSnapshot GetSnapshot();
};

} // namespace swmp
