#include "MpSession.h"
#include "ChatFormat.h"
#include "EnetTransport.h"
#include "MatchHandoff.h"
#include "Protocol.h"
#include "ShipInterpolator.h"
#include "../core/Logger.h"
#include "../core/Version.h"
#include "../hooks/ActivePauseController.h"
#include "../hooks/CampaignHooks.h"
#include "../hooks/EscapePodHooks.h"
#include "../hooks/FleetTransfer.h"
#include "../hooks/LobbyText.h"
#include "../hooks/MpHooks.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace swmp {

namespace {

enum class PendingOp : uint8_t {
    Host,
    Connect,
    Disconnect,
    Chat,
    SetPauseLocal,
    ToggleSync,
    SendOrder,
    SpawnArena,
    SendShipDestroyed,
    SendFleetConfig,
    SendHangarBudget,
    LaunchCustom,
    SendMatchReady,
    SendSpecial,
    SendShipLoadout,
    SendFlightSync,
    SendRescuePodSpawn,
    SendRescuePodPickupReq,
    SendRescuePodPickedUp,
    SendRescuePodDestroyed,
    SendCampaignSaveHeader,
    SendCampaignSaveChunk,
    SendCampaignSaveSyncAck,
    SendCampaignLaunchContract,
    SendCampaignContractResult,
    SendCampaignSpawnWave,
    SendCampaignClientCredits,
    SendMatchLeft,
    SendRoundPatrol,
    SendShipStance,
    SendShipCombatHud,
    SendPilotXp,
    SendPilotPerk,
    SendStationStockDelta,
};

struct Action {
    PendingOp   op;
    std::string strA;
    std::string strB;
    uint16_t    port = 27015;
    int32_t     intVal = 0;
    OrderType   orderType = OrderType::Move;
    uint32_t    shipId = 0;
    uint32_t    targetId = 0;
    float       destPos[3] = { 0.0f, 0.0f, 0.0f };
    uint32_t    moveFlags = 0;
    uint32_t    specialType = 0;
    bool        specialIsComplex = false;
    MsgShipLoadoutSync loadoutMsg{};
    MsgFlightSync flightMsg{};
    MsgRescuePodSpawn podSpawnMsg{};
    MsgRescuePodPickupReq podPickupReqMsg{};
    MsgRescuePodPickedUp podPickedUpMsg{};
    MsgRescuePodDestroyed podDestroyedMsg{};
    MsgCampaignSaveHeader campaignSaveHeaderMsg{};
    MsgCampaignSaveChunk campaignSaveChunkMsg{};
    MsgCampaignSaveSyncAck campaignSaveSyncAckMsg{};
    MsgCampaignLaunchContract campaignLaunchMsg{};
    MsgCampaignContractResult campaignResultMsg{};
    MsgCampaignSpawnWave campaignWaveMsg{};
    MsgCampaignClientCredits campaignClientCreditsMsg{};
    MsgRoundPatrolOrder roundPatrolMsg{};
    MsgShipStanceSync stanceMsg{};
    MsgShipCombatHudSync combatHudMsg{};
    MsgPilotXpSync pilotXpMsg{};
    MsgPilotPerkSync pilotPerkMsg{};
    MsgStationStockDelta stockDeltaMsg{};
};

struct RemoteShipTarget {
    ShipMotionState motion;
    float           curHP = 0.0f;
    float           curShield = 0.0f;
    bool            hasShield = false;
    bool            bDead = false;
    bool            bDocked = false;
};

std::mutex g_stateMutex;
std::unique_ptr<EnetTransport> g_transport;
std::vector<Action> g_pendingActions;
std::unordered_map<uint32_t, std::string> g_peerNames;
std::unordered_map<uint32_t, RemoteShipTarget> g_remoteTargets;
std::vector<MsgPlayerOrder> g_pendingRemoteOrders;
std::vector<MsgRoundPatrolOrder> g_pendingRemoteRoundPatrols;
std::vector<MsgShipStanceSync> g_pendingRemoteStances;
std::unordered_map<uint32_t, MsgShipCombatHudSync> g_pendingRemoteCombatHud;
std::unordered_map<uint32_t, MsgShipCombatHudSync> g_lastSentCombatHud;
std::atomic<ULONGLONG> g_lastCombatHudSyncMs{0};

struct SeenPilotPerks {
    bool initialized = false;
    std::unordered_set<std::string> passive;
    std::unordered_set<std::string> active;
};
std::unordered_map<uint32_t, float> g_pendingRemotePilotXp;
std::vector<MsgPilotPerkSync> g_pendingRemotePilotPerks;
std::unordered_map<uint32_t, float> g_lastSentPilotXp;
std::unordered_map<uint32_t, SeenPilotPerks> g_seenPilotPerks;
ULONGLONG g_lastPilotProgressSyncMs = 0;

bool CombatHudChanged(const MsgShipCombatHudSync& prev, const MsgShipCombatHudSync& cur) {
    if (prev.rocketCount != cur.rocketCount || prev.specialCount != cur.specialCount) {
        return true;
    }
    for (uint8_t i = 0; i < cur.rocketCount; ++i) {
        if (prev.rockets[i].slotIndex != cur.rockets[i].slotIndex ||
            prev.rockets[i].ammoCount != cur.rockets[i].ammoCount) {
            return true;
        }
    }
    for (uint8_t i = 0; i < cur.specialCount; ++i) {
        const SpecialStateEntry& a = prev.specials[i];
        const SpecialStateEntry& b = cur.specials[i];
        if (a.actionType != b.actionType || a.charges != b.charges) {
            return true;
        }
        const bool aActive = a.cooldown > 0.0f;
        const bool bActive = b.cooldown > 0.0f;
        if (aActive != bActive || std::fabs(a.cooldown - b.cooldown) >= 1.0f) {
            return true;
        }
    }
    return false;
}
std::vector<MsgUseSpecial> g_pendingRemoteSpecials;
std::vector<MsgShipLoadoutSync> g_pendingRemoteLoadouts;
std::vector<MsgStationStockDelta> g_pendingRemoteShopDeltas;
std::vector<MsgFlightSync> g_pendingRemoteFlights;
std::vector<MsgRescuePodSpawn> g_pendingClientPodSpawns;
std::vector<MsgRescuePodPickupReq> g_pendingHostPodPickupReqs;
std::vector<MsgRescuePodPickedUp> g_pendingClientPodPickups;
std::vector<MsgRescuePodDestroyed> g_pendingClientPodDestroys;
std::vector<MsgCampaignSaveHeader> g_pendingCampaignSaveHeaders;
struct IncomingCampaignSave {
    uint32_t revision = 0;
    std::string data;
};
std::vector<IncomingCampaignSave> g_pendingCampaignSaves;
std::vector<MsgCampaignLaunchContract> g_pendingCampaignLaunches;
std::vector<MsgCampaignSpawnWave> g_pendingCampaignWaves;
std::vector<MsgCampaignContractResult> g_pendingCampaignResults;
std::vector<int32_t> g_pendingClientCredits;
uint32_t g_rxSaveRev = 0;
uint32_t g_rxSaveTotalBytes = 0;
uint16_t g_rxSaveChunkCount = 0;
std::vector<std::string> g_rxSaveChunks;
std::vector<bool> g_rxSaveHave;
std::atomic<bool> g_pendingSendLocalLoadouts{false};
std::atomic<bool> g_pendingSendShopStockDeltas{false};
int32_t g_pendingGameCreditDelta = 0;
std::unordered_set<uint32_t> g_hostSeenAliveIds;
std::unordered_set<uint32_t> g_destroyedNetIds;
std::vector<uint32_t> g_pendingClientKills;
std::vector<MsgWeaponShot> g_pendingClientShots;
std::vector<MsgMissileLaunch> g_pendingClientMissiles;

HANDLE g_netThread = nullptr;
std::atomic<bool> g_netRunning{false};
std::atomic<bool> g_clientSyncActive{false};
std::atomic<bool> g_hostSyncActive{false};
std::atomic<bool> g_arenaModeAtomic{false};
std::atomic<bool> g_suppressDamage{false};
std::atomic<bool> g_isConnectedAtomic{false};

std::string g_playerName = "Player";
std::string g_targetIp = "127.0.0.1";
uint16_t    g_port = 27015;
std::string g_lastPauseBy;
int32_t     g_lastKnownPauseMode = -1;
ActivePauseController g_pauseController;
bool        g_syncEnabled = false;
bool        g_arenaMode = false;
uint32_t    g_arenaSeq = 0;
ArenaPreset g_arenaPreset = ArenaPreset::Fighters4v4;
bool        g_clearClientOrdersOnSync = false;
uint32_t    g_liveCarcasses = 0;
uint32_t    g_syncedShipCount = 0;
uint32_t    g_p1Alive = 0;
uint32_t    g_p2Alive = 0;
uint32_t    g_p1Wins = 0;
uint32_t    g_p2Wins = 0;
bool        g_arenaHadBothFleets = false;
bool        g_arenaVictoryLogged = false;
std::atomic<bool> g_headlessMatchEndedFlag{false};
ULONGLONG   g_matchEndDialogAtMs = 0;
bool        g_matchEndDialogFired = false;
uint8_t     g_matchEndLostBaseMask = 0;
bool        g_matchEndIsDraw = false;
uint64_t    g_ordersForwarded = 0;
uint64_t    g_shotsSynced = 0;
uint32_t    g_snapshotSeq = 0;
uint32_t    g_lastSnapshotRecvSeq = 0;
bool        g_hasLastSnapshotRecvSeq = false;
ULONGLONG   g_lastEntityScanMs = 0;
ULONGLONG   g_lastSnapshotSendMs = 0;
ULONGLONG   g_lastInterpMs = 0;

bool        g_hasPendingGamePause = false;
int32_t     g_pendingGamePauseMode = 0;
std::string g_pendingGamePauseActor;
bool        g_pendingRestorePauseHud = false;

bool        g_hasPendingArenaSpawn = false;
uint32_t    g_pendingArenaSeq = 0;
ArenaPreset g_pendingArenaPreset = ArenaPreset::Fighters4v4;
float       g_pendingArenaCenter[3] = { 12000.0f, 500.0f, 12000.0f };
float       g_currentArenaCenter[3] = { 0.0f, 0.0f, 0.0f };
std::string g_matchBanner;

constexpr uint32_t kCoopMaxWaves = 5;
uint32_t    g_coopWave = 0;
uint32_t    g_basesAlive = 0;
uint32_t    g_piratesAlive = 0;
bool        g_coopWaveHadPirates = false;
bool        g_hasPendingCoopWave = false;
uint32_t    g_pendingCoopWaveSeq = 0;
uint32_t    g_pendingCoopWaveNum = 0;
float       g_pendingCoopWaveCenter[3] = { 0.0f, 0.0f, 0.0f };
ULONGLONG   g_coopNextWaveAtMs = 0;

PlayerFleetConfig g_localFleet{};
PlayerFleetConfig g_remoteFleet{};
bool              g_localReady = false;
bool              g_remoteReady = false;
bool              g_hasRemoteFleet = false;
uint32_t          g_budgetCredits = kDefaultBudgetCredits;
ArenaPreset       g_customMode = ArenaPreset::CoopCustomHangar;
std::string       g_remotePlayerName;
std::string       g_remoteVersion;
bool              g_protocolMismatch = false;
bool              g_partnerLeftMatch = false;
bool              g_partnerDisconnected = false;
std::deque<std::string> g_chat;
std::deque<std::string> g_pendingScreenMessages;
bool              g_pendingHudPartnerLeft = false;
std::string       g_pendingHudDisconnectedName;
bool              g_pendingCampaignDisconnected = false;
bool              g_pendingCampaignConnectSync = false;
bool              g_pendingCampaignPartnerRetreat = false;
CampaignSyncStatus g_campaignSyncStatus = CampaignSyncStatus::NotSynced;
std::string       g_selectedContractId;
std::string       g_pendingCampaignHostLaunchId;
std::atomic<bool> g_matchAborted{false};
uint64_t          g_hangarRevision = 1;
bool              g_hasPendingCustomSpawn = false;
uint32_t          g_pendingCustomSeq = 0;
ArenaPreset       g_pendingCustomPreset = ArenaPreset::CoopCustomHangar;
float             g_pendingCustomCenter[3] = { 0.0f, 0.0f, 0.0f };
PlayerFleetConfig g_pendingP1Fleet{};
PlayerFleetConfig g_pendingP2Fleet{};

bool              g_headlessMatch = false;
MatchHandoffFile  g_handoff{};
bool              g_localMapReady = false;
bool              g_remoteMapReady = false;
bool              g_headlessLaunched = false;
ULONGLONG         g_lastHeadlessReconnectMs = 0;
int32_t           g_headlessCreditsEarned = 0;
uint8_t           g_headlessWavesCleared = 0;
uint8_t           g_headlessOutcome = 0;

struct TrackedLoot {
    uint32_t    lootId = 0;
    void*       ptr = nullptr;
    uint32_t    creditValue = 0;
    std::string moduleName;
    bool        pickupRequested = false;
    ULONGLONG   spawnTickMs = 0;
};

uint32_t                                g_nextLootId = 1;
std::unordered_map<uint32_t, TrackedLoot> g_lootById;
std::unordered_map<void*, uint32_t>       g_lootIdByPtr;
std::unordered_set<uint32_t>              g_collectedLootIds;
std::vector<MsgLootSpawn>                 g_pendingClientLootSpawns;
std::vector<void*>                        g_pendingLootRemovals;
ULONGLONG                                 g_lastLootScanMs = 0;

bool        g_autoJoinArmed = false;
ULONGLONG   g_autoJoinAtMs = 0;
std::string g_autoJoinIp = "127.0.0.1";
uint16_t    g_autoJoinPort = 27015;

void RefreshHookFlagsLocked() {
    const bool connected = g_transport && g_transport->IsConnected();
    const bool isHost = g_transport && g_transport->IsHost();
    const bool clientSync = g_syncEnabled && connected && !isHost;
    const bool hostSync   = g_syncEnabled && connected && isHost;
    g_clientSyncActive.store(clientSync, std::memory_order_release);
    g_hostSyncActive.store(hostSync, std::memory_order_release);
    g_arenaModeAtomic.store(g_arenaMode && g_syncEnabled && connected, std::memory_order_release);
    g_suppressDamage.store(clientSync, std::memory_order_release);
    g_isConnectedAtomic.store(connected, std::memory_order_release);
}

void ResetCombatStateLocked() {
    g_remoteTargets.clear();
    g_lastSnapshotRecvSeq = 0;
    g_hasLastSnapshotRecvSeq = false;
    g_pendingRemoteOrders.clear();
    g_pendingRemoteRoundPatrols.clear();
    g_pendingRemoteStances.clear();
    g_pendingRemoteCombatHud.clear();
    g_lastSentCombatHud.clear();
    g_lastCombatHudSyncMs.store(0, std::memory_order_release);
    g_pendingRemotePilotXp.clear();
    g_pendingRemotePilotPerks.clear();
    g_lastSentPilotXp.clear();
    g_seenPilotPerks.clear();
    g_lastPilotProgressSyncMs = 0;
    g_pendingRemoteSpecials.clear();
    g_pendingRemoteLoadouts.clear();
    g_pendingRemoteShopDeltas.clear();
    g_pendingRemoteFlights.clear();
    g_pendingClientPodSpawns.clear();
    g_pendingHostPodPickupReqs.clear();
    g_pendingClientPodPickups.clear();
    g_pendingClientPodDestroys.clear();
    g_pendingCampaignSaveHeaders.clear();
    g_pendingCampaignSaves.clear();
    g_pendingCampaignLaunches.clear();
    g_pendingCampaignWaves.clear();
    g_pendingCampaignResults.clear();
    g_pendingClientCredits.clear();
    g_rxSaveRev = 0;
    g_rxSaveTotalBytes = 0;
    g_rxSaveChunkCount = 0;
    g_rxSaveChunks.clear();
    g_rxSaveHave.clear();
    EscapePodHooks::ResetState();
    g_pendingSendLocalLoadouts.store(false, std::memory_order_release);
    g_pendingSendShopStockDeltas.store(false, std::memory_order_release);
    g_pendingGameCreditDelta = 0;
    MpHooks::ResetDockingStationState();
    g_hostSeenAliveIds.clear();
    g_destroyedNetIds.clear();
    g_pendingClientKills.clear();
    g_pendingClientShots.clear();
    g_pendingClientMissiles.clear();
    g_p1Alive = 0;
    g_p2Alive = 0;
    g_basesAlive = 0;
    g_piratesAlive = 0;
    g_coopWave = 0;
    g_coopWaveHadPirates = false;
    g_hasPendingCoopWave = false;
    g_coopNextWaveAtMs = 0;
    g_arenaHadBothFleets = false;
    g_arenaVictoryLogged = false;
    g_headlessMatchEndedFlag.store(false, std::memory_order_release);
    g_matchEndDialogAtMs = 0;
    g_matchEndDialogFired = false;
    g_matchEndLostBaseMask = 0;
    g_matchEndIsDraw = false;
    MpHooks::ResetMatchEndDialogFlag();
    g_syncedShipCount = 0;
    g_shotsSynced = 0;
    g_nextLootId = 1;
    g_lootById.clear();
    g_lootIdByPtr.clear();
    g_collectedLootIds.clear();
    g_pendingClientLootSpawns.clear();
    g_pendingLootRemovals.clear();
    g_lastLootScanMs = 0;
    g_pauseController.Reset(kPauseMode1x);
    g_hasPendingGamePause = false;
    g_pendingGamePauseActor.clear();
}

void RememberChatLocked(const std::string& sender, const std::string& text) {
    constexpr size_t kVisibleChatLines = 19;
    g_chat.push_back(sender + ": " + text);
    if (g_chat.size() > kVisibleChatLines) g_chat.pop_front();
}

void QueueScreenMessageLocked(const std::string& text) {
    if (text.empty()) return;
    constexpr size_t kMaxPendingScreenMessages = 16;
    g_pendingScreenMessages.push_back(text);
    while (g_pendingScreenMessages.size() > kMaxPendingScreenMessages) {
        g_pendingScreenMessages.pop_front();
    }
}

void EndMatchLocked(bool preserveRemoteReady = false) {
    g_arenaMode = false;
    g_syncEnabled = false;
    g_hasPendingArenaSpawn = false;
    g_hasPendingCustomSpawn = false;
    g_hasPendingCoopWave = false;
    g_localReady = false;
    if (!preserveRemoteReady) {
        g_remoteReady = false;
    }
    g_matchBanner.clear();
    g_lastPauseBy.clear();
    g_pendingRestorePauseHud = true;
    ResetCombatStateLocked();
    ++g_hangarRevision;
    RefreshHookFlagsLocked();
}

bool AbortMatchLocked(bool disconnected) {
    if (!g_arenaMode || g_arenaVictoryLogged || g_headlessMatch) return false;
    EndMatchLocked();
    g_partnerLeftMatch = !disconnected;
    g_partnerDisconnected = disconnected;
    g_matchAborted.store(true, std::memory_order_release);
    return true;
}

void QueueHostShipDestroyedLocked(uint32_t netId) {
    if (netId == 0u || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected() || !g_syncEnabled) {
        return;
    }
    if (!g_destroyedNetIds.insert(netId).second) {
        return;
    }
    g_hostSeenAliveIds.erase(netId);
    Action act{};
    act.op = PendingOp::SendShipDestroyed;
    act.shipId = netId;
    g_pendingActions.push_back(act);
    MP_LOG_INFO("[KILL] Ship #%u destroyed (broadcasting to clients)", netId);
}

void CopyStr(char* dst, size_t dstSize, const std::string& src) {
    if (!dst || dstSize == 0) return;
    std::strncpy(dst, src.c_str(), dstSize - 1);
    dst[dstSize - 1] = '\0';
}

void SendHello(uint32_t peerId) {
    if (!g_transport) return;
    MsgHello msg{};
    msg.hdr = { MsgType::Hello, 0, kProtocolVersion };
    CopyStr(msg.playerName, sizeof(msg.playerName), g_playerName);
    CopyStr(msg.swMpVersion, sizeof(msg.swMpVersion), kSwMpVersion);
    CopyStr(msg.dx12Version, sizeof(msg.dx12Version), "in-game");
    g_transport->Send(peerId, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastSetPause(int32_t mode, const std::string& sender, uint32_t excludePeerId) {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgSetPause msg{};
    msg.hdr = { MsgType::SetPause, 0, kProtocolVersion };
    msg.mode = mode;
    CopyStr(msg.sender, sizeof(msg.sender), sender);

    if (excludePeerId == 0) {
        g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
    } else {
        for (const auto& [id, name] : g_peerNames) {
            (void)name;
            if (id != excludePeerId) {
                g_transport->Send(id, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
            }
        }
    }
}

void BroadcastSyncState(bool enabled, const std::string& sender, uint32_t excludePeerId) {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgSyncState msg{};
    msg.hdr = { MsgType::SyncState, 0, kProtocolVersion };
    msg.enabled = enabled ? 1u : 0u;
    CopyStr(msg.sender, sizeof(msg.sender), sender);

    if (excludePeerId == 0) {
        g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
    } else {
        for (const auto& [id, name] : g_peerNames) {
            (void)name;
            if (id != excludePeerId) {
                g_transport->Send(id, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
            }
        }
    }
}

void BroadcastSpawnArena(uint32_t seq, ArenaPreset preset, const float center[3], const std::string& sender, uint32_t excludePeerId) {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgSpawnArena msg{};
    msg.hdr = { MsgType::SpawnArena, 0, kProtocolVersion };
    msg.arenaSeq = seq;
    msg.preset = preset;
    msg.center[0] = center[0];
    msg.center[1] = center[1];
    msg.center[2] = center[2];
    CopyStr(msg.sender, sizeof(msg.sender), sender);

    if (excludePeerId == 0) {
        g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
    } else {
        for (const auto& [id, name] : g_peerNames) {
            (void)name;
            if (id != excludePeerId) {
                g_transport->Send(id, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
            }
        }
    }
}

void BroadcastCoopWave(uint32_t seq, uint32_t waveNum, const float center[3]) {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgCoopWave msg{};
    msg.hdr = { MsgType::CoopWave, 0, kProtocolVersion };
    msg.arenaSeq = seq;
    msg.waveNum = waveNum;
    msg.center[0] = center[0];
    msg.center[1] = center[1];
    msg.center[2] = center[2];
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastFleetConfigLocked() {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgFleetConfig msg{};
    msg.hdr = { MsgType::FleetConfig, 0, kProtocolVersion };
    msg.fleet = g_localFleet;
    msg.isReady = g_localReady ? 1u : 0u;
    CopyStr(msg.playerName, sizeof(msg.playerName), g_playerName);
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastHangarBudgetLocked() {
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    MsgHangarBudget msg{};
    msg.hdr = { MsgType::HangarBudget, 0, kProtocolVersion };
    msg.budgetCredits = g_budgetCredits;
    msg.selectedCustomMode = g_customMode;
    CopyStr(msg.selectedContractId, sizeof(msg.selectedContractId), g_selectedContractId);
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastLaunchCustomLocked(uint32_t seq, ArenaPreset preset, const float center[3],
                               const PlayerFleetConfig& p1Fleet, const PlayerFleetConfig& p2Fleet) {
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    MsgLaunchCustom msg{};
    msg.hdr = { MsgType::LaunchCustom, 0, kProtocolVersion };
    msg.arenaSeq = seq;
    msg.preset = preset;
    msg.center[0] = center[0];
    msg.center[1] = center[1];
    msg.center[2] = center[2];
    msg.p1Fleet = p1Fleet;
    msg.p2Fleet = p2Fleet;
    CopyStr(msg.sender, sizeof(msg.sender), g_playerName);
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastMatchReadyLocked() {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgMatchReady msg{};
    msg.hdr = { MsgType::MatchReady, 0, kProtocolVersion };
    msg.mapLoaded = g_localMapReady ? 1u : 0u;
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void PersistHeadlessResultLocked() {
    if (!g_headlessMatch || !g_handoff.resultPath[0]) return;
    MatchResultFile res{};
    res.magic = kMatchResultMagic;
    res.version = kMatchHandoffVersion;
    res.creditsEarned = g_headlessCreditsEarned;
    res.outcome = g_headlessOutcome;
    res.wavesCleared = g_headlessWavesCleared;
    WriteMatchResult(g_handoff.resultPath, res);
}

void FormatFightBannerLocked() {
    char buf[192] = {};
    if (IsCoopPreset(g_arenaPreset)) {
        std::snprintf(buf, sizeof(buf),
                      "CO-OP #%u: Protect BOTH Motherships! Wave 1/%u incoming in 3s...",
                      g_arenaSeq, kCoopMaxWaves);
    } else {
        std::snprintf(buf, sizeof(buf), "ROUND #%u [%s] - FIGHT! (Series %u : %u)",
                      g_arenaSeq, ArenaPresetLabel(g_arenaPreset), g_p1Wins, g_p2Wins);
    }
    g_matchBanner = buf;
}

ArenaPreset ClampCustomMode(ArenaPreset p) {
    if (p == ArenaPreset::DuelCustomHangar) return ArenaPreset::DuelCustomHangar;
    if (p == ArenaPreset::CoopCampaign) return ArenaPreset::CoopCampaign;
    return ArenaPreset::CoopCustomHangar;
}

void ProcessAction(const Action& act) {
    if (!g_transport) return;
    switch (act.op) {
    case PendingOp::Host:
        g_playerName = act.strA.empty() ? "Host" : act.strA;
        g_port = act.port;
        g_peerNames.clear();
        ResetCombatStateLocked();
        g_arenaMode = false;
        g_p1Wins = 0;
        g_p2Wins = 0;
        g_matchBanner.clear();
        g_lastPauseBy.clear();
        g_pendingRestorePauseHud = true;
        g_localReady = false;
        g_remoteReady = false;
        g_hasRemoteFleet = false;
        g_remotePlayerName.clear();
        g_remoteVersion.clear();
        g_protocolMismatch = false;
        g_partnerLeftMatch = false;
        g_partnerDisconnected = false;
        g_chat.clear();
        g_pendingScreenMessages.clear();
        g_pendingHudPartnerLeft = false;
        g_pendingHudDisconnectedName.clear();
        ++g_hangarRevision;
        if (g_transport->StartHost(act.port, 4)) {
            MP_LOG_INFO("[NET] Hosting on UDP port %u as '%s'", act.port, g_playerName.c_str());
        }
        RefreshHookFlagsLocked();
        break;

    case PendingOp::Connect:
        g_playerName = act.strA.empty() ? "Client" : act.strA;
        g_targetIp = act.strB.empty() ? "127.0.0.1" : act.strB;
        g_port = act.port;
        g_peerNames.clear();
        ResetCombatStateLocked();
        g_arenaMode = false;
        g_p1Wins = 0;
        g_p2Wins = 0;
        g_matchBanner.clear();
        g_lastPauseBy.clear();
        g_pendingRestorePauseHud = true;
        g_localReady = false;
        g_remoteReady = false;
        g_hasRemoteFleet = false;
        g_remotePlayerName.clear();
        g_remoteVersion.clear();
        g_protocolMismatch = false;
        g_partnerLeftMatch = false;
        g_partnerDisconnected = false;
        g_chat.clear();
        g_pendingScreenMessages.clear();
        g_pendingHudPartnerLeft = false;
        g_pendingHudDisconnectedName.clear();
        ++g_hangarRevision;
        if (g_transport->Connect(g_targetIp, act.port)) {
            MP_LOG_INFO("[NET] Connecting to %s:%u as '%s'", g_targetIp.c_str(), act.port, g_playerName.c_str());
        }
        RefreshHookFlagsLocked();
        break;

    case PendingOp::Disconnect:
        g_transport->Disconnect();
        g_peerNames.clear();
        ResetCombatStateLocked();
        g_syncEnabled = false;
        g_arenaMode = false;
        g_p1Wins = 0;
        g_p2Wins = 0;
        g_matchBanner.clear();
        g_lastPauseBy.clear();
        g_pendingRestorePauseHud = true;
        g_localReady = false;
        g_remoteReady = false;
        g_hasRemoteFleet = false;
        g_remotePlayerName.clear();
        g_remoteVersion.clear();
        g_protocolMismatch = false;
        g_partnerLeftMatch = false;
        g_partnerDisconnected = false;
        g_chat.clear();
        g_pendingScreenMessages.clear();
        g_pendingHudPartnerLeft = false;
        g_pendingHudDisconnectedName.clear();
        ++g_hangarRevision;
        RefreshHookFlagsLocked();
        MP_LOG_INFO("[NET] Disconnected");
        break;

    case PendingOp::Chat: {
        const std::string clean = SanitizeChatText(act.strA, 191);
        if (!clean.empty()) {
            RememberChatLocked(g_playerName, clean);
            QueueScreenMessageLocked(FormatScreenChatLine(g_playerName, clean));
            MP_LOG_INFO("[CHAT] %s: %s", g_playerName.c_str(), clean.c_str());
            if (g_transport->IsConnected()) {
                MsgChat msg{};
                msg.hdr = { MsgType::Chat, 0, kProtocolVersion };
                CopyStr(msg.sender, sizeof(msg.sender), g_playerName);
                CopyStr(msg.text, sizeof(msg.text), clean);
                g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
            }
        }
        break;
    }

    case PendingOp::SetPauseLocal:
        if (g_syncEnabled && g_transport && g_transport->IsConnected()) {
            const PauseDecision dec = g_pauseController.RequestLocalSetMode(
                GetTickCount64(), act.intVal, g_playerName, g_transport->IsHost());
            if (!dec.accepted) {
                break;
            }
            g_lastPauseBy = g_pauseController.GetLastActorName();
            g_lastKnownPauseMode = dec.targetMode;
            g_pendingGamePauseMode = dec.targetMode;
            g_pendingGamePauseActor = g_lastPauseBy;
            g_hasPendingGamePause = true;
            MP_LOG_INFO("[SYNC] Lobby -> %s (by %s)", PauseModeLabel(dec.targetMode), g_lastPauseBy.c_str());
            if (dec.shouldSendPacket) {
                BroadcastSetPause(dec.targetMode, g_lastPauseBy, 0);
            }
        } else {
            g_lastPauseBy = g_playerName;
            g_lastKnownPauseMode = act.intVal;
            g_pendingGamePauseMode = act.intVal;
            g_pendingGamePauseActor.clear();
            g_hasPendingGamePause = true;
            MP_LOG_INFO("[SYNC] Lobby -> %s (by %s)", PauseModeLabel(act.intVal), g_playerName.c_str());
            BroadcastSetPause(act.intVal, g_playerName, 0);
        }
        break;

    case PendingOp::ToggleSync:
        g_syncEnabled = (act.intVal != 0);
        ResetCombatStateLocked();
        if (g_syncEnabled && !g_transport->IsHost()) {
            g_clearClientOrdersOnSync = true;
        }
        RefreshHookFlagsLocked();
        MP_LOG_INFO("[SYNC] Entity Sync %s (by %s)", g_syncEnabled ? "ENABLED" : "DISABLED", g_playerName.c_str());
        BroadcastSyncState(g_syncEnabled, g_playerName, 0);
        break;

    case PendingOp::SendOrder:
        if (g_transport->IsConnected()) {
            MsgPlayerOrder msg{};
            msg.hdr = { MsgType::PlayerOrder, 0, kProtocolVersion };
            msg.orderType = act.orderType;
            msg.shipId = act.shipId;
            msg.targetId = act.targetId;
            msg.destPos[0] = act.destPos[0];
            msg.destPos[1] = act.destPos[1];
            msg.destPos[2] = act.destPos[2];
            msg.moveFlags = act.moveFlags;
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendRoundPatrol:
        if (g_transport->IsConnected()) {
            MsgRoundPatrolOrder msg = act.roundPatrolMsg;
            msg.hdr = { MsgType::RoundPatrolOrder, 0, kProtocolVersion };
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendShipStance:
        if (g_transport->IsConnected()) {
            MsgShipStanceSync msg = act.stanceMsg;
            msg.hdr = { MsgType::ShipStanceSync, 0, kProtocolVersion };
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendShipCombatHud:
        if (g_transport->IsConnected()) {
            MsgShipCombatHudSync msg = act.combatHudMsg;
            msg.hdr = { MsgType::ShipCombatHudSync, 0, kProtocolVersion };
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendPilotXp:
        if (g_transport->IsConnected()) {
            MsgPilotXpSync msg = act.pilotXpMsg;
            msg.hdr = { MsgType::PilotXpSync, 0, kProtocolVersion };
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendPilotPerk:
        if (g_transport->IsConnected()) {
            MsgPilotPerkSync msg = act.pilotPerkMsg;
            msg.hdr = { MsgType::PilotPerkSync, 0, kProtocolVersion };
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SpawnArena:
        if (g_transport->IsConnected()) {
            g_partnerLeftMatch = false;
            g_partnerDisconnected = false;
            const ArenaPreset preset = ClampArenaPreset(static_cast<uint8_t>(act.intVal));
            ++g_arenaSeq;
            g_arenaPreset = preset;
            g_arenaMode = true;
            g_syncEnabled = true;
            ResetCombatStateLocked();
            g_pendingArenaSeq = g_arenaSeq;
            g_pendingArenaPreset = preset;
            g_pendingArenaCenter[0] = MpHooks::ArenaMapExpected() ? 0.0f : 12000.0f;
            g_pendingArenaCenter[1] = MpHooks::ArenaMapExpected() ? 0.0f : 500.0f;
            g_pendingArenaCenter[2] = MpHooks::ArenaMapExpected()
                ? (static_cast<float>((g_arenaSeq - 1u) % 3u) * 350.0f - 350.0f)
                : (12000.0f + static_cast<float>((g_arenaSeq - 1u) % 5u) * 600.0f);
            g_currentArenaCenter[0] = g_pendingArenaCenter[0];
            g_currentArenaCenter[1] = g_pendingArenaCenter[1];
            g_currentArenaCenter[2] = g_pendingArenaCenter[2];
            g_hasPendingArenaSpawn = true;
            g_localReady = false;
            g_remoteReady = false;
            FormatFightBannerLocked();
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[ARENA] Launching 1v1 #%u [%s] (by %s)",
                        g_arenaSeq, ArenaPresetLabel(preset), g_playerName.c_str());
            BroadcastSpawnArena(g_arenaSeq, preset, g_pendingArenaCenter, g_playerName, 0);
        }
        break;

    case PendingOp::SendShipDestroyed:
        if (g_transport->IsConnected()) {
            MsgShipDestroyed msg{};
            msg.hdr = { MsgType::ShipDestroyed, 0, kProtocolVersion };
            msg.netId = act.shipId;
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendFleetConfig:
        BroadcastFleetConfigLocked();
        break;

    case PendingOp::SendHangarBudget:
        BroadcastHangarBudgetLocked();
        break;

    case PendingOp::LaunchCustom:
        if (g_transport->IsConnected() && g_transport->IsHost()) {
            const uint32_t localCost = ComputeFleetCost(g_localFleet);
            const uint32_t remoteCost = ComputeFleetCost(g_remoteFleet);
            if (!g_localReady || !g_remoteReady || !g_hasRemoteFleet) {
                MP_LOG_INFO("[HANGAR] Cannot launch: both players must be READY!");
                break;
            }
            if (localCost > g_budgetCredits || remoteCost > g_budgetCredits) {
                MP_LOG_ERROR("[HANGAR] Cannot launch: fleet exceeds budget (%u Cr)!", g_budgetCredits);
                break;
            }
            g_partnerLeftMatch = false;
            g_partnerDisconnected = false;
            const ArenaPreset preset = ClampCustomMode(static_cast<ArenaPreset>(act.intVal));
            g_customMode = preset;
            ++g_arenaSeq;
            g_arenaPreset = preset;
            g_arenaMode = true;
            g_syncEnabled = true;
            ResetCombatStateLocked();
            g_pendingCustomSeq = g_arenaSeq;
            g_pendingCustomPreset = preset;
            g_pendingCustomCenter[0] = MpHooks::ArenaMapExpected() ? 0.0f : 12000.0f;
            g_pendingCustomCenter[1] = MpHooks::ArenaMapExpected() ? 0.0f : 500.0f;
            const bool freshMap = !MpHooks::IsEmptyArenaMapLoaded() && MpHooks::ArenaMapExpected();
            g_pendingCustomCenter[2] = freshMap ? 0.0f : MpHooks::ArenaMapExpected()
                ? (static_cast<float>((g_arenaSeq - 1u) % 3u) * 350.0f - 350.0f)
                : (12000.0f + static_cast<float>((g_arenaSeq - 1u) % 5u) * 600.0f);
            g_currentArenaCenter[0] = g_pendingCustomCenter[0];
            g_currentArenaCenter[1] = g_pendingCustomCenter[1];
            g_currentArenaCenter[2] = g_pendingCustomCenter[2];
            g_pendingP1Fleet = g_localFleet;
            g_pendingP2Fleet = g_remoteFleet;
            g_hasPendingCustomSpawn = true;
            g_localReady = false;
            g_remoteReady = false;
            ++g_hangarRevision;
            FormatFightBannerLocked();
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[HANGAR] Launching %s #%u! (P1: %u Cr, P2: %u Cr)",
                        ArenaPresetLabel(preset), g_arenaSeq, localCost, remoteCost);
            BroadcastLaunchCustomLocked(g_arenaSeq, preset, g_pendingCustomCenter, g_pendingP1Fleet, g_pendingP2Fleet);
        }
        break;

    case PendingOp::SendMatchReady:
        BroadcastMatchReadyLocked();
        break;

    case PendingOp::SendSpecial:
        if (g_transport->IsConnected()) {
            MsgUseSpecial msg{};
            msg.hdr = { MsgType::UseSpecial, 0, kProtocolVersion };
            msg.casterNetId = act.shipId;
            msg.targetNetId = act.targetId;
            msg.actionType  = act.specialType;
            msg.isComplex   = act.specialIsComplex ? 1u : 0u;
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendShipLoadout:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.loadoutMsg, sizeof(act.loadoutMsg), true);
        }
        break;

    case PendingOp::SendStationStockDelta:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.stockDeltaMsg, sizeof(act.stockDeltaMsg), true);
        }
        break;

    case PendingOp::SendFlightSync:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.flightMsg, sizeof(act.flightMsg), true);
        }
        break;

    case PendingOp::SendRescuePodSpawn:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.podSpawnMsg, sizeof(act.podSpawnMsg), true);
        }
        break;

    case PendingOp::SendRescuePodPickupReq:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.podPickupReqMsg, sizeof(act.podPickupReqMsg), true);
        }
        break;

    case PendingOp::SendRescuePodPickedUp:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.podPickedUpMsg, sizeof(act.podPickedUpMsg), true);
        }
        break;

    case PendingOp::SendRescuePodDestroyed:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.podDestroyedMsg, sizeof(act.podDestroyedMsg), true);
        }
        break;

    case PendingOp::SendCampaignSaveHeader:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignSaveHeaderMsg, sizeof(act.campaignSaveHeaderMsg), true);
        }
        break;

    case PendingOp::SendCampaignSaveChunk:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignSaveChunkMsg, sizeof(act.campaignSaveChunkMsg), true);
        }
        break;

    case PendingOp::SendCampaignSaveSyncAck:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignSaveSyncAckMsg, sizeof(act.campaignSaveSyncAckMsg), true);
        }
        break;

    case PendingOp::SendCampaignLaunchContract:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignLaunchMsg, sizeof(act.campaignLaunchMsg), true);
        }
        break;

    case PendingOp::SendCampaignContractResult:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignResultMsg, sizeof(act.campaignResultMsg), true);
        }
        break;

    case PendingOp::SendCampaignSpawnWave:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignWaveMsg, sizeof(act.campaignWaveMsg), true);
        }
        break;

    case PendingOp::SendMatchLeft:
        if (g_transport->IsConnected()) {
            const MsgMatchLeft msg{{MsgType::MatchLeft, 0, kProtocolVersion}};
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        break;

    case PendingOp::SendCampaignClientCredits:
        if (g_transport->IsConnected()) {
            g_transport->Broadcast(EnetTransport::kChanReliable, &act.campaignClientCreditsMsg, sizeof(act.campaignClientCreditsMsg), true);
        }
        break;
    }
}

void HandlePacket(uint32_t peerId, const std::vector<uint8_t>& payload) {
    if (payload.size() < sizeof(MsgHeader)) return;
    MsgHeader hdr{};
    std::memcpy(&hdr, payload.data(), sizeof(MsgHeader));
    if (hdr.version != kProtocolVersion) {
        g_protocolMismatch = true;
        MP_LOG_ERROR("[NET] Protocol version mismatch (%u != %u)", hdr.version, kProtocolVersion);
        return;
    }

    switch (hdr.type) {
    case MsgType::Hello:
        if (payload.size() >= sizeof(MsgHello)) {
            MsgHello msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.playerName[sizeof(msg.playerName) - 1] = '\0';
            msg.swMpVersion[sizeof(msg.swMpVersion) - 1] = '\0';
            g_peerNames[peerId] = msg.playerName;
            g_remoteVersion = msg.swMpVersion;
            MP_LOG_INFO("[NET] Peer #%u identified as '%s'", peerId, msg.playerName);
            if (g_transport && g_transport->IsHost()) {
                if (g_lastKnownPauseMode >= 0) {
                    MsgSetPause sync{};
                    sync.hdr = { MsgType::SetPause, 0, kProtocolVersion };
                    sync.mode = g_lastKnownPauseMode;
                    CopyStr(sync.sender, sizeof(sync.sender), g_lastPauseBy.empty() ? g_playerName : g_lastPauseBy);
                    g_transport->Send(peerId, EnetTransport::kChanReliable, &sync, sizeof(sync), true);
                }
                if (g_syncEnabled) {
                    MsgSyncState st{};
                    st.hdr = { MsgType::SyncState, 0, kProtocolVersion };
                    st.enabled = 1u;
                    CopyStr(st.sender, sizeof(st.sender), g_playerName);
                    g_transport->Send(peerId, EnetTransport::kChanReliable, &st, sizeof(st), true);
                }
            }
        }
        break;

    case MsgType::Chat:
        if (payload.size() >= sizeof(MsgChat)) {
            MsgChat msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            msg.text[sizeof(msg.text) - 1] = '\0';
            const std::string clean = SanitizeChatText(msg.text, 191);
            if (!clean.empty()) {
                RememberChatLocked(msg.sender, clean);
                QueueScreenMessageLocked(FormatScreenChatLine(msg.sender, clean));
                MP_LOG_INFO("[CHAT] %s: %s", msg.sender, clean.c_str());
                if (g_transport && g_transport->IsHost()) {
                    CopyStr(msg.text, sizeof(msg.text), clean);
                    for (const auto& [id, name] : g_peerNames) {
                        (void)name;
                        if (id != peerId) {
                            g_transport->Send(id, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
                        }
                    }
                }
            }
        }
        break;

    case MsgType::SetPause:
        if (payload.size() >= sizeof(MsgSetPause)) {
            MsgSetPause msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            const bool isLocalHost = g_transport && g_transport->IsHost();
            const bool remoteIsHost = !isLocalHost;
            const std::string sender = msg.sender[0] ? msg.sender : "Remote";
            const PauseDecision dec = g_pauseController.ApplyRemoteSetPause(
                GetTickCount64(), msg.mode, sender, remoteIsHost, isLocalHost);
            if (dec.accepted) {
                g_lastPauseBy = g_pauseController.GetLastActorName();
                g_lastKnownPauseMode = dec.targetMode;
                g_pendingGamePauseMode = dec.targetMode;
                g_pendingGamePauseActor = g_lastPauseBy;
                g_hasPendingGamePause = true;
                MP_LOG_INFO("[SYNC] Remote -> %s (by %s)", PauseModeLabel(dec.targetMode), g_lastPauseBy.c_str());
                if (isLocalHost) {
                    BroadcastSetPause(dec.targetMode, g_lastPauseBy, peerId);
                }
            } else if (dec.shouldBroadcastAuthoritative && isLocalHost) {
                const std::string hostActor = g_pauseController.GetLastActorName();
                MP_LOG_INFO("[SYNC] Host pause tie-break (%s): re-broadcasting %s (by %s)",
                            dec.rejectReason ? dec.rejectReason : "conflict",
                            PauseModeLabel(dec.targetMode), hostActor.c_str());
                BroadcastSetPause(dec.targetMode, hostActor, 0);
            } else {
                MP_LOG_INFO("[SYNC] Ignored remote pause -> %s (by %s, reason=%s)",
                            PauseModeLabel(msg.mode), sender.c_str(),
                            dec.rejectReason ? dec.rejectReason : "rejected");
            }
        }
        break;

    case MsgType::SyncState:
        if (payload.size() >= sizeof(MsgSyncState)) {
            MsgSyncState msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            g_syncEnabled = (msg.enabled != 0u);
            ResetCombatStateLocked();
            if (g_syncEnabled && g_transport && !g_transport->IsHost()) {
                g_clearClientOrdersOnSync = true;
            }
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[SYNC] Entity Sync %s (by %s)", g_syncEnabled ? "ENABLED" : "DISABLED",
                        msg.sender[0] ? msg.sender : "Remote");
            if (g_transport && g_transport->IsHost()) {
                BroadcastSyncState(g_syncEnabled, msg.sender, peerId);
            }
        }
        break;

    case MsgType::ShipSnapshot:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgShipSnapshotHeader)) {
            MsgShipSnapshotHeader snapHdr{};
            std::memcpy(&snapHdr, payload.data(), sizeof(snapHdr));
            if (!IsAcceptedSnapshotSeq(snapHdr.tickSeq, g_lastSnapshotRecvSeq, g_hasLastSnapshotRecvSeq)) {
                break;
            }
            if (IsNewerSnapshotSeq(snapHdr.tickSeq, g_lastSnapshotRecvSeq, g_hasLastSnapshotRecvSeq)) {
                g_lastSnapshotRecvSeq = snapHdr.tickSeq;
                g_hasLastSnapshotRecvSeq = true;
            }
            const uint64_t nowMs = GetTickCount64();
            const size_t availEntries = (payload.size() - sizeof(MsgShipSnapshotHeader)) / sizeof(ShipStateEntry);
            const size_t n = std::min<size_t>(snapHdr.count, availEntries);
            const auto* entries = reinterpret_cast<const ShipStateEntry*>(payload.data() + sizeof(MsgShipSnapshotHeader));
            for (size_t i = 0; i < n; ++i) {
                const auto& e = entries[i];
                if (g_destroyedNetIds.count(e.entityId) > 0) {
                    continue;
                }
                auto& dst = g_remoteTargets[e.entityId];
                dst.curHP = e.curHP;
                dst.curShield = e.curShield;
                dst.bDead = (e.flags & 1u) != 0u;
                dst.hasShield = (e.flags & 2u) != 0u;
                dst.bDocked = (e.flags & 4u) != 0u;
                PushShipSnapshot(dst.motion, e.pos, e.quat, nowMs, dst.bDead || dst.bDocked);
            }
        }
        break;

    case MsgType::PlayerOrder:
        if (g_transport && payload.size() >= sizeof(MsgPlayerOrder)) {
            MsgPlayerOrder ord{};
            std::memcpy(&ord, payload.data(), sizeof(ord));
            if (g_transport->IsHost() || g_syncEnabled) {
                g_pendingRemoteOrders.push_back(ord);
            }
        }
        break;

    case MsgType::RoundPatrolOrder:
        if (g_transport && payload.size() >= sizeof(MsgRoundPatrolOrder)) {
            MsgRoundPatrolOrder ord{};
            std::memcpy(&ord, payload.data(), sizeof(ord));
            if (ord.waypointCount > 0u && ord.waypointCount <= kMaxPatrolWaypoints &&
                (g_transport->IsHost() || g_syncEnabled)) {
                g_pendingRemoteRoundPatrols.push_back(ord);
            }
        }
        break;

    case MsgType::ShipStanceSync:
        if (g_transport && payload.size() >= sizeof(MsgShipStanceSync)) {
            MsgShipStanceSync st{};
            std::memcpy(&st, payload.data(), sizeof(st));
            const bool validRole = (st.kind == StanceKind::WingRole && st.value >= 0 && st.value <= 3);
            const bool validToggle = (st.kind == StanceKind::WeaponToggle && (st.value == 0 || st.value == 1));
            if ((validRole || validToggle) && (g_transport->IsHost() || g_syncEnabled)) {
                g_pendingRemoteStances.push_back(st);
            }
        }
        break;

    case MsgType::ShipCombatHudSync:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled &&
            payload.size() >= sizeof(MsgShipCombatHudSync)) {
            MsgShipCombatHudSync hud{};
            std::memcpy(&hud, payload.data(), sizeof(hud));
            if (hud.rocketCount <= kMaxSyncedRocketSlots && hud.specialCount <= kMaxSyncedSpecials) {
                g_pendingRemoteCombatHud[hud.shipId] = hud;
            }
        }
        break;

    case MsgType::PilotXpSync:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled &&
            payload.size() >= sizeof(MsgPilotXpSync)) {
            MsgPilotXpSync xpMsg{};
            std::memcpy(&xpMsg, payload.data(), sizeof(xpMsg));
            if (std::isfinite(xpMsg.xp) && xpMsg.xp >= 0.0f) {
                g_pendingRemotePilotXp[xpMsg.shipId] = xpMsg.xp;
            }
        }
        break;

    case MsgType::PilotPerkSync:
        if (g_transport && payload.size() >= sizeof(MsgPilotPerkSync)) {
            MsgPilotPerkSync pk{};
            std::memcpy(&pk, payload.data(), sizeof(pk));
            pk.perkName[sizeof(pk.perkName) - 1] = '\0';
            if (pk.perkName[0] != '\0' && (pk.isActive == 0u || pk.isActive == 1u) &&
                (pk.isUnlearn == 0u || pk.isUnlearn == 1u)) {
                if (g_transport->IsHost()) {
                    if (!g_arenaMode || IsFleet2NetId(pk.shipId)) {
                        g_pendingRemotePilotPerks.push_back(pk);
                    }
                } else if (g_syncEnabled) {
                    g_pendingRemotePilotPerks.push_back(pk);
                }
            }
        }
        break;

    case MsgType::SpawnArena:
        if (payload.size() >= sizeof(MsgSpawnArena)) {
            MsgSpawnArena msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            g_partnerLeftMatch = false;
            g_partnerDisconnected = false;
            const ArenaPreset preset = ClampArenaPreset(static_cast<uint8_t>(msg.preset));
            g_arenaSeq = msg.arenaSeq;
            g_arenaPreset = preset;
            g_arenaMode = true;
            g_syncEnabled = true;
            ResetCombatStateLocked();
            g_pendingArenaSeq = msg.arenaSeq;
            g_pendingArenaPreset = preset;
            g_pendingArenaCenter[0] = msg.center[0];
            g_pendingArenaCenter[1] = msg.center[1];
            g_pendingArenaCenter[2] = msg.center[2];
            g_currentArenaCenter[0] = msg.center[0];
            g_currentArenaCenter[1] = msg.center[1];
            g_currentArenaCenter[2] = msg.center[2];
            g_hasPendingArenaSpawn = true;
            g_localReady = false;
            g_remoteReady = false;
            FormatFightBannerLocked();
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[ARENA] Remote spawn 1v1 #%u [%s] (by %s)",
                        msg.arenaSeq, ArenaPresetLabel(preset), msg.sender[0] ? msg.sender : "Remote");
            if (g_transport && g_transport->IsHost()) {
                BroadcastSpawnArena(msg.arenaSeq, preset, msg.center, msg.sender, peerId);
            }
        }
        break;

    case MsgType::ShipDestroyed:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgShipDestroyed)) {
            MsgShipDestroyed msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (g_destroyedNetIds.insert(msg.netId).second) {
                g_remoteTargets.erase(msg.netId);
                g_pendingClientKills.push_back(msg.netId);
            }
        }
        break;

    case MsgType::WeaponShot:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgWeaponShot)) {
            MsgWeaponShot msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (g_pendingClientShots.size() < 128) {
                g_pendingClientShots.push_back(msg);
            }
            ++g_shotsSynced;
        }
        break;

    case MsgType::MissileLaunch:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgMissileLaunch)) {
            MsgMissileLaunch msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.rocketName[sizeof(msg.rocketName) - 1] = '\0';
            msg.guidanceName[sizeof(msg.guidanceName) - 1] = '\0';
            msg.warheadName[sizeof(msg.warheadName) - 1] = '\0';
            g_pendingClientMissiles.push_back(msg);
            ++g_shotsSynced;
        }
        break;

    case MsgType::CoopWave:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgCoopWave)) {
            MsgCoopWave msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            g_coopWave = msg.waveNum;
            g_coopWaveHadPirates = false;
            g_pendingCoopWaveSeq = msg.arenaSeq;
            g_pendingCoopWaveNum = msg.waveNum;
            g_pendingCoopWaveCenter[0] = msg.center[0];
            g_pendingCoopWaveCenter[1] = msg.center[1];
            g_pendingCoopWaveCenter[2] = msg.center[2];
            g_hasPendingCoopWave = true;
            char banner[192] = {};
            std::snprintf(banner, sizeof(banner),
                          "CO-OP WAVE %u/%u - DEFEND BOTH MOTHERSHIPS!",
                          msg.waveNum, kCoopMaxWaves);
            g_matchBanner = banner;
            MP_LOG_INFO("[CO-OP] Pirate Wave %u/%u incoming!", msg.waveNum, kCoopMaxWaves);
        }
        break;

    case MsgType::FleetConfig:
        if (payload.size() >= sizeof(MsgFleetConfig)) {
            MsgFleetConfig msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.playerName[sizeof(msg.playerName) - 1] = '\0';
            SanitizeFleetConfig(msg.fleet);
            const bool newReady = (msg.isReady != 0u);
            const bool readyChanged = (g_remoteReady != newReady) || !g_hasRemoteFleet;
            g_remoteFleet = msg.fleet;
            g_remoteReady = newReady;
            g_hasRemoteFleet = true;
            if (msg.playerName[0]) {
                g_remotePlayerName = msg.playerName;
            }
            ++g_hangarRevision;
            if (readyChanged) {
                MP_LOG_INFO("[HANGAR] %s is %s (%u pilots, %u/%u Cr)",
                            g_remotePlayerName.empty() ? "Partner" : g_remotePlayerName.c_str(),
                            g_remoteReady ? "READY" : "NOT READY",
                            static_cast<unsigned>(CountActivePilots(g_remoteFleet)),
                            ComputeFleetCost(g_remoteFleet),
                            g_budgetCredits);
            }
        }
        break;

    case MsgType::HangarBudget:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgHangarBudget)) {
            MsgHangarBudget msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.selectedContractId[sizeof(msg.selectedContractId) - 1] = '\0';
            const uint32_t oldBudget = g_budgetCredits;
            g_budgetCredits = std::clamp(msg.budgetCredits, kMinBudgetCredits, kMaxBudgetCredits);
            g_customMode = ClampCustomMode(msg.selectedCustomMode);
            g_selectedContractId = msg.selectedContractId;
            if (!IsCampaignPreset(g_customMode) && ComputeFleetCost(g_localFleet) > g_budgetCredits && g_localReady) {
                g_localReady = false;
                g_pendingActions.push_back({ PendingOp::SendFleetConfig });
            }
            ++g_hangarRevision;
            if (g_budgetCredits != oldBudget) {
                MP_LOG_INFO("[SHOP] Host set Hangar Budget -> %u Cr (%s)",
                            g_budgetCredits, ArenaPresetLabel(g_customMode));
            }
        }
        break;

    case MsgType::LaunchCustom:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgLaunchCustom)) {
            MsgLaunchCustom msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            SanitizeFleetConfig(msg.p1Fleet);
            SanitizeFleetConfig(msg.p2Fleet);
            g_partnerLeftMatch = false;
            g_partnerDisconnected = false;
            const ArenaPreset preset = ClampCustomMode(msg.preset);
            g_customMode = preset;
            g_arenaSeq = msg.arenaSeq;
            g_arenaPreset = preset;
            g_arenaMode = true;
            g_syncEnabled = true;
            ResetCombatStateLocked();
            g_pendingCustomSeq = msg.arenaSeq;
            g_pendingCustomPreset = preset;
            g_pendingCustomCenter[0] = msg.center[0];
            g_pendingCustomCenter[1] = msg.center[1];
            g_pendingCustomCenter[2] = msg.center[2];
            g_currentArenaCenter[0] = msg.center[0];
            g_currentArenaCenter[1] = msg.center[1];
            g_currentArenaCenter[2] = msg.center[2];
            g_pendingP1Fleet = msg.p1Fleet;
            g_pendingP2Fleet = msg.p2Fleet;
            g_hasPendingCustomSpawn = true;
            g_localReady = false;
            g_remoteReady = false;
            ++g_hangarRevision;
            FormatFightBannerLocked();
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[HANGAR] Host '%s' launched %s #%u!",
                        msg.sender[0] ? msg.sender : "Host",
                        ArenaPresetLabel(preset),
                        msg.arenaSeq);
        }
        break;

    case MsgType::MatchReady:
        if (payload.size() >= sizeof(MsgMatchReady)) {
            MsgMatchReady msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.mapLoaded != 0u && !g_remoteMapReady) {
                g_remoteMapReady = true;
                MP_LOG_INFO("[MATCH] Partner arena map loaded and ready!");
            }
        }
        break;

    case MsgType::LootSpawn:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgLootSpawn)) {
            MsgLootSpawn msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.moduleName[sizeof(msg.moduleName) - 1] = '\0';
            if (g_collectedLootIds.count(msg.lootId) == 0 && g_lootById.count(msg.lootId) == 0) {
                g_pendingClientLootSpawns.push_back(msg);
            }
        }
        break;

    case MsgType::LootPickupReq:
        if (g_transport && g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgLootPickupReq)) {
            MsgLootPickupReq req{};
            std::memcpy(&req, payload.data(), sizeof(req));
            auto it = g_lootById.find(req.lootId);
            if (it != g_lootById.end() && g_collectedLootIds.insert(req.lootId).second) {
                const TrackedLoot loot = it->second;
                if (loot.ptr) {
                    g_lootIdByPtr.erase(loot.ptr);
                    g_pendingLootRemovals.push_back(loot.ptr);
                }
                g_lootById.erase(it);

                g_headlessCreditsEarned += static_cast<int32_t>(loot.creditValue);
                g_budgetCredits = (std::min)(kMaxBudgetCredits, g_budgetCredits + loot.creditValue);
                g_pendingGameCreditDelta += static_cast<int32_t>(loot.creditValue);
                ++g_hangarRevision;
                PersistHeadlessResultLocked();

                MsgLootCollected col{};
                col.hdr = { MsgType::LootCollected, 0, kProtocolVersion };
                col.lootId = loot.lootId;
                col.collectorNetId = req.collectorNetId;
                col.creditValue = loot.creditValue;
                CopyStr(col.moduleName, sizeof(col.moduleName), loot.moduleName);
                g_transport->Broadcast(EnetTransport::kChanReliable, &col, sizeof(col), true);
                BroadcastHangarBudgetLocked();
                MP_LOG_INFO("[LOOT] Ally Base #%u salvaged %s (+%u Cr shared for BOTH players!)",
                            req.collectorNetId, loot.moduleName.c_str(), loot.creditValue);
            }
        }
        break;

    case MsgType::LootCollected:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgLootCollected)) {
            MsgLootCollected col{};
            std::memcpy(&col, payload.data(), sizeof(col));
            col.moduleName[sizeof(col.moduleName) - 1] = '\0';
            if (g_collectedLootIds.insert(col.lootId).second) {
                auto it = g_lootById.find(col.lootId);
                if (it != g_lootById.end()) {
                    if (it->second.ptr) {
                        g_lootIdByPtr.erase(it->second.ptr);
                        g_pendingLootRemovals.push_back(it->second.ptr);
                    }
                    g_lootById.erase(it);
                }
                g_headlessCreditsEarned += static_cast<int32_t>(col.creditValue);
                g_pendingGameCreditDelta += static_cast<int32_t>(col.creditValue);
                PersistHeadlessResultLocked();
                MP_LOG_INFO("[LOOT] Shared salvage (%s): +%u Cr for BOTH players! (Total earned: %d Cr)",
                            col.moduleName[0] ? col.moduleName : "cargo",
                            col.creditValue,
                            g_headlessCreditsEarned);
            }
        }
        break;

    case MsgType::UseSpecial:
        if (g_transport && g_syncEnabled && payload.size() >= sizeof(MsgUseSpecial)) {
            MsgUseSpecial msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (g_transport->IsHost()) {
                if (!g_arenaMode || IsFleet2NetId(msg.casterNetId)) {
                    g_pendingRemoteSpecials.push_back(msg);
                }
            } else {
                if (!g_arenaMode || !IsFleet2NetId(msg.casterNetId)) {
                    g_pendingRemoteSpecials.push_back(msg);
                }
            }
        }
        break;

    case MsgType::ShipLoadoutSync:
        if (g_transport && g_syncEnabled && g_arenaMode && payload.size() >= sizeof(MsgShipLoadoutSync)) {
            MsgShipLoadoutSync msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.moduleCount <= kMaxSyncedModulesPerShip) {
                const bool validOwner = g_transport->IsHost()
                    ? IsFleet2NetId(msg.shipNetId)
                    : IsFleet1NetId(msg.shipNetId);
                if (validOwner) {
                    msg.hullTemplate[sizeof(msg.hullTemplate) - 1] = '\0';
                    msg.pilotId[sizeof(msg.pilotId) - 1] = '\0';
                    for (uint8_t i = 0; i < msg.moduleCount; ++i) {
                        msg.modules[i][31] = '\0';
                    }
                    g_pendingRemoteLoadouts.push_back(msg);
                }
            }
        }
        break;

    case MsgType::StationStockDelta:
        if (g_transport && g_syncEnabled && g_arenaMode && payload.size() >= sizeof(MsgStationStockDelta)) {
            MsgStationStockDelta msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.entryCount > 0 && msg.entryCount <= kMaxStationStockDeltas) {
                for (uint8_t i = 0; i < msg.entryCount; ++i) {
                    msg.entries[i].itemName[31] = '\0';
                }
                g_pendingRemoteShopDeltas.push_back(msg);
            }
        }
        break;

    case MsgType::FlightSync:
        if (g_transport && g_syncEnabled && g_arenaMode && payload.size() >= sizeof(MsgFlightSync)) {
            MsgFlightSync msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.memberCount > 0 && msg.memberCount <= kMaxSyncedFlightMembers) {
                const bool validOwner = g_transport->IsHost()
                    ? IsFleet2NetId(msg.memberNetIds[0])
                    : IsFleet1NetId(msg.memberNetIds[0]);
                if (validOwner) {
                    g_pendingRemoteFlights.push_back(msg);
                }
            }
        }
        break;

    case MsgType::RescuePodSpawn:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgRescuePodSpawn)) {
            MsgRescuePodSpawn msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.pilotId[sizeof(msg.pilotId) - 1] = '\0';
            g_pendingClientPodSpawns.push_back(msg);
        }
        break;

    case MsgType::RescuePodPickupReq:
        if (g_transport && g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgRescuePodPickupReq)) {
            MsgRescuePodPickupReq req{};
            std::memcpy(&req, payload.data(), sizeof(req));
            g_pendingHostPodPickupReqs.push_back(req);
        }
        break;

    case MsgType::RescuePodPickedUp:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgRescuePodPickedUp)) {
            MsgRescuePodPickedUp msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.pilotId[sizeof(msg.pilotId) - 1] = '\0';
            g_pendingClientPodPickups.push_back(msg);
        }
        break;

    case MsgType::RescuePodDestroyed:
        if (g_transport && !g_transport->IsHost() && g_syncEnabled && payload.size() >= sizeof(MsgRescuePodDestroyed)) {
            MsgRescuePodDestroyed msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.pilotId[sizeof(msg.pilotId) - 1] = '\0';
            g_pendingClientPodDestroys.push_back(msg);
        }
        break;

    case MsgType::CampaignSaveHeader:
        if (g_transport && payload.size() >= sizeof(MsgCampaignSaveHeader)) {
            if (g_transport->IsHost()) {
                MP_LOG_INFO("[CAMPAIGN][WARN] Ignoring CampaignSaveHeader from client peer #%u", peerId);
                break;
            }
            MsgCampaignSaveHeader msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.campaignId[sizeof(msg.campaignId) - 1] = '\0';
            g_rxSaveRev = msg.revision;
            g_rxSaveTotalBytes = msg.totalBytes;
            g_rxSaveChunkCount = 0;
            g_rxSaveChunks.clear();
            g_rxSaveHave.clear();
            g_pendingCampaignSaveHeaders.push_back(msg);
        }
        break;

    case MsgType::CampaignSaveChunk:
        if (g_transport && payload.size() >= sizeof(MsgCampaignSaveChunk)) {
            if (g_transport->IsHost()) {
                MP_LOG_INFO("[CAMPAIGN][WARN] Ignoring CampaignSaveChunk from client peer #%u", peerId);
                break;
            }
            MsgCampaignSaveChunk msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.chunkCount > 0 && msg.chunkCount <= 512 &&
                msg.chunkIndex < msg.chunkCount &&
                msg.payloadLen <= kCampaignSaveChunkMaxBytes) {
                if (g_rxSaveRev != msg.revision) {
                    MP_LOG_INFO("[CAMPAIGN][WARN] Ignoring chunk for unexpected save rev=%u (expected=%u)",
                                msg.revision, g_rxSaveRev);
                    break;
                }
                if (g_rxSaveChunkCount != msg.chunkCount) {
                    g_rxSaveChunkCount = msg.chunkCount;
                    g_rxSaveChunks.assign(msg.chunkCount, {});
                    g_rxSaveHave.assign(msg.chunkCount, false);
                }
                g_rxSaveChunks[msg.chunkIndex].assign(msg.data, msg.payloadLen);
                g_rxSaveHave[msg.chunkIndex] = true;
                bool complete = true;
                for (bool have : g_rxSaveHave) {
                    if (!have) { complete = false; break; }
                }
                if (complete) {
                    std::string full;
                    for (const auto& part : g_rxSaveChunks) full += part;
                    if (g_rxSaveTotalBytes != 0 && full.size() != g_rxSaveTotalBytes) {
                        MP_LOG_ERROR("[CAMPAIGN] Reassembled save rev=%u size mismatch (%zu != %u)",
                                     g_rxSaveRev, full.size(), g_rxSaveTotalBytes);
                    } else {
                        g_pendingCampaignSaves.push_back({ g_rxSaveRev, std::move(full) });
                    }
                    g_rxSaveRev = 0;
                    g_rxSaveTotalBytes = 0;
                    g_rxSaveChunkCount = 0;
                    g_rxSaveChunks.clear();
                    g_rxSaveHave.clear();
                }
            }
        }
        break;

    case MsgType::CampaignSaveSyncAck:
        if (g_transport && g_transport->IsHost() && payload.size() >= sizeof(MsgCampaignSaveSyncAck)) {
            MsgCampaignSaveSyncAck msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            g_campaignSyncStatus = msg.status;
            ++g_hangarRevision;
            MP_LOG_INFO("[CAMPAIGN] Client save sync ACK status=%u rev=%u",
                        static_cast<unsigned>(msg.status), msg.clientRevision);
        }
        break;

    case MsgType::CampaignLaunchContract:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgCampaignLaunchContract)) {
            MsgCampaignLaunchContract msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.contractId[sizeof(msg.contractId) - 1] = '\0';
            msg.levelName[sizeof(msg.levelName) - 1] = '\0';
            g_pendingCampaignLaunches.push_back(msg);
        }
        break;

    case MsgType::CampaignContractResult:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgCampaignContractResult)) {
            MsgCampaignContractResult msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.contractId[sizeof(msg.contractId) - 1] = '\0';
            g_pendingCampaignResults.push_back(msg);
        }
        break;

    case MsgType::CampaignSpawnWave:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgCampaignSpawnWave)) {
            MsgCampaignSpawnWave msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.contractId[sizeof(msg.contractId) - 1] = '\0';
            g_pendingCampaignWaves.push_back(msg);
        }
        break;

    case MsgType::MatchLeft:
        MP_LOG_INFO("[MATCH] Partner left the match");
        if (g_arenaVictoryLogged) {
            EndMatchLocked(true);
            g_matchAborted.store(true, std::memory_order_release);
        } else if (g_transport && g_transport->IsHost() && IsCampaignPreset(g_arenaPreset)) {
            g_pendingCampaignPartnerRetreat = true;
        } else {
            AbortMatchLocked(false);
            g_pendingHudPartnerLeft = true;
        }
        break;

    case MsgType::CampaignClientCredits:
        if (g_transport && g_transport->IsHost() && payload.size() >= sizeof(MsgCampaignClientCredits)) {
            MsgCampaignClientCredits msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            if (msg.credits >= 0) {
                g_pendingClientCredits.push_back(msg.credits);
            }
        }
        break;
    }
}

void PumpNetworkOnce() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport) return;

    const ULONGLONG now = GetTickCount64();
    if (g_autoJoinArmed && now >= g_autoJoinAtMs) {
        g_autoJoinArmed = false;
        g_pendingActions.push_back({ PendingOp::Connect, g_playerName, g_autoJoinIp, g_autoJoinPort, 0 });
    }

    if (g_headlessMatch && !g_handoff.isHost && !g_autoJoinArmed &&
        !g_transport->IsConnected() && (now - g_lastHeadlessReconnectMs >= 2000u)) {
        g_lastHeadlessReconnectMs = now;
        if (!g_transport->IsActive()) {
            g_pendingActions.push_back({ PendingOp::Connect, g_playerName, g_targetIp, g_port, 0 });
        }
    }

    if (!g_pendingActions.empty()) {
        std::vector<Action> actions = std::move(g_pendingActions);
        g_pendingActions.clear();
        for (const auto& act : actions) {
            ProcessAction(act);
        }
    }

    std::vector<NetEvent> events;
    g_transport->Poll(events);
    for (const auto& ev : events) {
        if (ev.type == NetEvent::Type::Connected) {
            g_peerNames[ev.peerId] = "Peer";
            g_partnerLeftMatch = false;
            g_partnerDisconnected = false;
            MP_LOG_INFO("[NET] Peer #%u connected!", ev.peerId);
            SendHello(ev.peerId);
            BroadcastFleetConfigLocked();
            if (g_transport->IsHost()) {
                BroadcastHangarBudgetLocked();
                if (IsCampaignPreset(g_customMode)) {
                    g_campaignSyncStatus = CampaignSyncStatus::NotSynced;
                    g_pendingCampaignConnectSync = true;
                }
            }
            if (g_localMapReady) {
                BroadcastMatchReadyLocked();
            }
            RefreshHookFlagsLocked();
        } else if (ev.type == NetEvent::Type::Disconnected) {
            const std::string nm = g_peerNames.count(ev.peerId) ? g_peerNames[ev.peerId] : "Peer";
            g_peerNames.erase(ev.peerId);
            const bool wasSyncEnabled = g_syncEnabled;
            const bool abortedMatch = AbortMatchLocked(true);
            g_pendingCampaignDisconnected = true;
            if (abortedMatch || wasSyncEnabled) {
                g_pendingHudDisconnectedName = nm;
            }
            if (g_transport && !g_transport->IsHost()) {
                g_transport->Disconnect();
            }
            ResetCombatStateLocked();
            g_syncEnabled = false;
            g_arenaMode = false;
            g_hasPendingArenaSpawn = false;
            g_hasPendingCustomSpawn = false;
            g_hasPendingCoopWave = false;
            g_pendingRestorePauseHud = true;
            g_p1Wins = 0;
            g_p2Wins = 0;
            g_matchBanner.clear();
            g_localReady = false;
            g_remoteReady = false;
            g_hasRemoteFleet = false;
            g_remotePlayerName.clear();
            g_remoteVersion.clear();
            g_protocolMismatch = false;
            g_campaignSyncStatus = CampaignSyncStatus::NotSynced;
            g_pendingCampaignConnectSync = false;
            g_pendingCampaignPartnerRetreat = false;
            g_chat.clear();
            ++g_hangarRevision;
            RefreshHookFlagsLocked();
            MP_LOG_INFO("[NET] Peer #%u ('%s') disconnected", ev.peerId, nm.c_str());
        } else if (ev.type == NetEvent::Type::Packet) {
            HandlePacket(ev.peerId, ev.payload);
        }
    }
}

DWORD WINAPI NetThreadProc(LPVOID) {
    while (g_netRunning.load(std::memory_order_acquire)) {
        PumpNetworkOnce();
        Sleep(10);
    }
    return 0;
}

void StopFleet2ShipsOnHost() {
    std::unordered_map<uint32_t, void*> entityMap;
    MpHooks::BuildEntityMap(entityMap, true);
    const float zero[3] = { 0.0f, 0.0f, 0.0f };
    uint32_t stopped = 0;
    for (const auto& [id, shipPtr] : entityMap) {
        if (IsFleet2NetId(id) &&
            MpHooks::IsFlightLeader(shipPtr) &&
            MpHooks::ExecuteRemoteOrder(shipPtr, OrderType::Stop, nullptr, zero, 1u)) {
            ++stopped;
        }
    }
    if (stopped > 0u) {
        MP_LOG_INFO("[ORDER] Host initialized %u Fleet2 flight leaders in Stop state", stopped);
    }
}

std::string ReadEnvStr(const char* name, const char* fallback) {
    char buf[256] = {};
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) {
        return std::string(buf);
    }
    return fallback ? std::string(fallback) : std::string();
}

void LerpAndApplyRemoteShips(float dt, bool arenaOnly) {
    std::unordered_map<uint32_t, RemoteShipTarget> targetsCopy;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (g_remoteTargets.empty()) return;
        targetsCopy = g_remoteTargets;
    }

    std::unordered_map<uint32_t, void*> entityMap;
    MpHooks::BuildEntityMap(entityMap, arenaOnly);

    const uint64_t nowMs = GetTickCount64();
    const bool paused = (MpHooks::GetCurrentPauseMode() == 0);
    uint32_t matched = 0;

    for (auto& [id, tgt] : targetsCopy) {
        if (!tgt.motion.hasTarget) continue;
        auto it = entityMap.find(id);
        if (it == entityMap.end()) continue;

        void* carcass = it->second;
        const bool localDocked = MpHooks::IsShipDocked(carcass);
        if (tgt.bDocked && !tgt.bDead) {
            if (!localDocked) {
                if (MpHooks::ForceDockShipNative(id, carcass, !IsFleet2NetId(id))) {
                    MP_LOG_INFO("[DOCK] Client synced ship #%u -> DOCKED", id);
                }
            }
            MpHooks::UpdateDockedShipVitals(carcass, tgt.curHP, tgt.curShield, tgt.hasShield);
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                auto git = g_remoteTargets.find(id);
                if (git != g_remoteTargets.end()) {
                    git->second.motion.snappedOnce = false;
                    git->second.motion.vel[0] = git->second.motion.vel[1] = git->second.motion.vel[2] = 0.0f;
                }
            }
            ++matched;
            continue;
        }
        if (!tgt.bDocked && !tgt.bDead && localDocked) {
            if (MpHooks::ForceUndockShipNative(id, carcass)) {
                MP_LOG_INFO("[DOCK] Client synced ship #%u -> UNDOCKED", id);
            }
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                auto git = g_remoteTargets.find(id);
                if (git != g_remoteTargets.end()) {
                    git->second.motion.snappedOnce = false;
                    git->second.motion.vel[0] = git->second.motion.vel[1] = git->second.motion.vel[2] = 0.0f;
                }
            }
            tgt.motion.snappedOnce = false;
        }

        float outPos[3] = { tgt.motion.pos[0], tgt.motion.pos[1], tgt.motion.pos[2] };
        float outQuat[4] = { tgt.motion.quat[0], tgt.motion.quat[1], tgt.motion.quat[2], tgt.motion.quat[3] };

        float curPos[3] = {};
        float curQuat[4] = {};
        if (tgt.motion.snappedOnce && MpHooks::ReadShipTransform(carcass, curPos, curQuat)) {
            SampleShipTransform(tgt.motion, curPos, curQuat, dt, nowMs, paused, outPos, outQuat);
        } else {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            auto git = g_remoteTargets.find(id);
            if (git != g_remoteTargets.end()) {
                git->second.motion.snappedOnce = true;
            }
        }

        MpHooks::ApplyShipTransformAndHp(carcass, outPos, outQuat, tgt.curHP, tgt.curShield, tgt.hasShield, tgt.bDead);
        ++matched;
    }

    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_syncedShipCount = matched;
}

} // namespace

void MpSession::InitFromEnv() {
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_transport = std::make_unique<EnetTransport>();
        g_pendingActions.clear();
        g_peerNames.clear();
        ResetCombatStateLocked();
        g_hasPendingGamePause = false;
        g_hasPendingArenaSpawn = false;
        g_hasPendingCustomSpawn = false;
        g_syncEnabled = false;
        g_arenaMode = false;
        g_arenaSeq = 0;
        g_arenaPreset = ArenaPreset::Fighters4v4;
        g_p1Wins = 0;
        g_p2Wins = 0;
        g_matchBanner.clear();
        g_ordersForwarded = 0;
        g_budgetCredits = kDefaultBudgetCredits;
        g_customMode = ArenaPreset::CoopCustomHangar;
        g_localFleet = MakeStarterFleet(g_budgetCredits);
        g_remoteFleet = MakeStarterFleet(g_budgetCredits);
        g_localReady = false;
        g_remoteReady = false;
        g_hasRemoteFleet = false;
        g_remotePlayerName.clear();
        g_remoteVersion.clear();
        g_protocolMismatch = false;
        g_chat.clear();
        g_hangarRevision = 1;
        RefreshHookFlagsLocked();

        g_playerName = ReadEnvStr("SW_MP_NAME", "Player");
        g_targetIp   = ReadEnvStr("SW_MP_IP", "127.0.0.1");
        const std::string portStr = ReadEnvStr("SW_MP_PORT", "27015");
        g_port = static_cast<uint16_t>(std::clamp(std::atoi(portStr.c_str()), 1024, 65535));

        g_headlessMatch = false;
        g_localMapReady = false;
        g_remoteMapReady = false;
        g_headlessLaunched = false;
        g_headlessCreditsEarned = 0;
        g_headlessWavesCleared = 0;
        g_headlessOutcome = 0;
        g_lastHeadlessReconnectMs = GetTickCount64();

        const std::string matchFile = ReadEnvStr("SW_MP_MATCH_FILE", "");
        if (!matchFile.empty() && ReadMatchHandoff(matchFile.c_str(), g_handoff)) {
            g_headlessMatch = true;
            g_playerName = g_handoff.playerName[0] ? g_handoff.playerName : g_playerName;
            g_targetIp   = g_handoff.targetIp[0] ? g_handoff.targetIp : g_targetIp;
            g_port       = g_handoff.port;
            g_budgetCredits = g_handoff.budgetCredits;
            g_customMode = ClampCustomMode(g_handoff.preset);
            SanitizeFleetConfig(g_handoff.p1Fleet);
            SanitizeFleetConfig(g_handoff.p2Fleet);
            g_localFleet = g_handoff.isHost ? g_handoff.p1Fleet : g_handoff.p2Fleet;
            g_remoteFleet = g_handoff.isHost ? g_handoff.p2Fleet : g_handoff.p1Fleet;
            g_hasRemoteFleet = true;
            g_localReady = true;
            g_remoteReady = true;
            PersistHeadlessResultLocked();
            MP_LOG_INFO("[MATCH] Loaded handoff file (%s, port=%u, preset=%s)",
                        g_handoff.isHost ? "HOST" : "CLIENT",
                        g_port,
                        ArenaPresetLabel(g_customMode));
            if (g_handoff.isHost) {
                g_pendingActions.push_back({ PendingOp::Host, g_playerName, "", g_port, 0 });
            } else {
                g_autoJoinArmed = true;
                g_autoJoinAtMs = GetTickCount64() + 500;
                g_autoJoinIp = g_targetIp;
                g_autoJoinPort = g_port;
            }
        } else {
            const std::string autoMode = ReadEnvStr("SW_MP_AUTO", "");
            if (autoMode == "host") {
                g_pendingActions.push_back({ PendingOp::Host, g_playerName, "", g_port, 0 });
            } else if (autoMode == "join") {
                const std::string delayStr = ReadEnvStr("SW_MP_DELAY", "1500");
                const ULONGLONG delayMs = static_cast<ULONGLONG>(std::clamp(std::atoi(delayStr.c_str()), 0, 30000));
                g_autoJoinArmed = true;
                g_autoJoinAtMs = GetTickCount64() + delayMs;
                g_autoJoinIp = g_targetIp;
                g_autoJoinPort = g_port;
            }
        }
    }

    g_netRunning.store(true, std::memory_order_release);
    g_netThread = CreateThread(nullptr, 0, NetThreadProc, nullptr, 0, nullptr);
}

void MpSession::Shutdown() {
    g_clientSyncActive.store(false, std::memory_order_release);
    g_hostSyncActive.store(false, std::memory_order_release);
    g_arenaModeAtomic.store(false, std::memory_order_release);
    g_suppressDamage.store(false, std::memory_order_release);
    g_isConnectedAtomic.store(false, std::memory_order_release);
    g_netRunning.store(false, std::memory_order_release);
    if (g_netThread) {
        WaitForSingleObject(g_netThread, 2000);
        CloseHandle(g_netThread);
        g_netThread = nullptr;
    }

    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.clear();
    g_peerNames.clear();
    ResetCombatStateLocked();
    if (g_transport) {
        if (g_arenaMode && g_transport->IsConnected()) {
            const MsgMatchLeft msg{{MsgType::MatchLeft, 0, kProtocolVersion}};
            g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
        }
        g_transport->Disconnect();
        g_transport.reset();
    }
}

void MpSession::RequestHost(const std::string& playerName, uint16_t port) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::Host, playerName, "", port, 0 });
}

void MpSession::RequestConnect(const std::string& playerName, const std::string& ip, uint16_t port) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::Connect, playerName, ip, port, 0 });
}

void MpSession::RequestDisconnect() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::Disconnect, "", "", 0, 0 });
}

void MpSession::RequestSendChat(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::Chat, text, "", 0, 0 });
}

void MpSession::RequestSetPause(int32_t mode) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::SetPauseLocal, "", "", 0, mode });
}

void MpSession::RequestToggleSync(bool enabled) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::ToggleSync, "", "", 0, enabled ? 1 : 0 });
}

void MpSession::RequestSpawnArena(ArenaPreset preset) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_pendingActions.push_back({ PendingOp::SpawnArena, "", "", 0, static_cast<int32_t>(preset) });
}

PlayerFleetConfig MpSession::GetLocalFleetConfig() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return g_localFleet;
}

PlayerFleetConfig MpSession::GetRemoteFleetConfig() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return g_remoteFleet;
}

void MpSession::UpdateLocalFleetConfig(const PlayerFleetConfig& cfg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    PlayerFleetConfig clean = cfg;
    SanitizeFleetConfig(clean);
    g_localFleet = clean;
    if (g_localReady) {
        g_localReady = false;
        MP_LOG_INFO("[HANGAR] Fleet modified -> Ready reset to NOT READY");
    }
    ++g_hangarRevision;
    g_pendingActions.push_back({ PendingOp::SendFleetConfig });
}

void MpSession::RequestSetReady(bool ready) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    SanitizeFleetConfig(g_localFleet);
    const uint32_t spent = ComputeFleetCost(g_localFleet);
    if (ready && !IsCampaignPreset(g_customMode) && spent > g_budgetCredits) {
        g_localReady = false;
        ++g_hangarRevision;
        MP_LOG_ERROR("[HANGAR] Cannot set READY: spent %u Cr exceeds budget %u Cr!", spent, g_budgetCredits);
        g_pendingActions.push_back({ PendingOp::SendFleetConfig });
        return;
    }
    if (g_localReady != ready) {
        g_localReady = ready;
        ++g_hangarRevision;
        MP_LOG_INFO("[HANGAR] You are now %s (%u pilots, %u/%u Cr)",
                    ready ? "READY" : "NOT READY",
                    static_cast<unsigned>(CountActivePilots(g_localFleet)),
                    spent,
                    g_budgetCredits);
    }
    g_pendingActions.push_back({ PendingOp::SendFleetConfig });
}

void MpSession::RequestSetBudget(uint32_t budgetCredits, ArenaPreset customMode) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (g_transport && g_transport->IsActive() && !g_transport->IsHost()) {
        return;
    }
    const uint32_t clampedBudget = std::clamp(budgetCredits, kMinBudgetCredits, kMaxBudgetCredits);
    const ArenaPreset mode = ClampCustomMode(customMode);
    const bool modeChanged = (mode != g_customMode);
    const bool changed = (clampedBudget != g_budgetCredits) || modeChanged;
    g_budgetCredits = clampedBudget;
    g_customMode = mode;
    if (modeChanged) {
        g_campaignSyncStatus = CampaignSyncStatus::NotSynced;
        if (IsCampaignPreset(mode) && g_transport && g_transport->IsConnected() && g_transport->IsHost()) {
            g_pendingCampaignConnectSync = true;
        }
    }

    bool localReadyCleared = false;
    if (!IsCampaignPreset(g_customMode) && ComputeFleetCost(g_localFleet) > g_budgetCredits && g_localReady) {
        g_localReady = false;
        localReadyCleared = true;
    }
    if (!IsCampaignPreset(g_customMode) && ComputeFleetCost(g_remoteFleet) > g_budgetCredits && g_remoteReady) {
        g_remoteReady = false;
    }
    ++g_hangarRevision;
    if (changed) {
        MP_LOG_INFO("[SHOP] Budget -> %u Cr | Mode: %s", g_budgetCredits, ArenaPresetLabel(g_customMode));
    }
    g_pendingActions.push_back({ PendingOp::SendHangarBudget });
    if (localReadyCleared) {
        g_pendingActions.push_back({ PendingOp::SendFleetConfig });
    }
}

void MpSession::RequestSetCampaignContract(const std::string& contractId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (g_transport && g_transport->IsActive() && !g_transport->IsHost()) {
        return;
    }
    if (g_selectedContractId == contractId) {
        return;
    }
    g_selectedContractId = contractId;
    ++g_hangarRevision;
    g_pendingActions.push_back({ PendingOp::SendHangarBudget });
}

void MpSession::RequestLaunchCustomMatch(ArenaPreset customMode) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) {
        MP_LOG_INFO("[HANGAR] Only Host can launch when both players are READY");
        return;
    }
    if (!g_localReady || !g_remoteReady || !g_hasRemoteFleet) {
        MP_LOG_INFO("[HANGAR] Both players must click READY before launching!");
        return;
    }
    g_pendingActions.push_back({ PendingOp::LaunchCustom, "", "", 0, static_cast<int32_t>(ClampCustomMode(customMode)) });
}

void MpSession::RequestLaunchCampaignContract(const std::string& contractId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) {
        return;
    }
    if (!g_localReady || !g_remoteReady || contractId.empty()) {
        return;
    }
    if (g_campaignSyncStatus != CampaignSyncStatus::Synced) {
        MP_LOG_ERROR("[CAMPAIGN] Refusing to launch '%s': campaign save not synced (status=%u)",
                     contractId.c_str(), static_cast<unsigned>(g_campaignSyncStatus));
        return;
    }
    g_selectedContractId = contractId;
    g_pendingCampaignHostLaunchId = contractId;
}

void MpSession::BeginCampaignContractSession(bool isHost) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected()) {
        return;
    }
    (void)isHost;
    g_partnerLeftMatch = false;
    g_partnerDisconnected = false;
    g_customMode = ArenaPreset::CoopCampaign;
    g_arenaPreset = ArenaPreset::CoopCampaign;
    ++g_arenaSeq;
    g_arenaMode = true;
    g_syncEnabled = true;
    ResetCombatStateLocked();
    g_localReady = false;
    g_remoteReady = false;
    ++g_hangarRevision;
    RefreshHookFlagsLocked();
}

void MpSession::MarkCampaignContractFinished() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_arenaVictoryLogged = true;
}

bool MpSession::IsClientSyncActive() {
    return g_clientSyncActive.load(std::memory_order_acquire);
}

bool MpSession::IsHostSyncActive() {
    return g_hostSyncActive.load(std::memory_order_acquire);
}

bool MpSession::IsArenaModeActive() {
    return g_arenaModeAtomic.load(std::memory_order_acquire);
}

bool MpSession::IsConnectedAtomic() {
    return g_isConnectedAtomic.load(std::memory_order_acquire);
}

bool MpSession::ShouldSuppressClientDamage() {
    return g_suppressDamage.load(std::memory_order_acquire);
}

bool MpSession::IsHeadlessMatch() {
    return g_headlessMatch;
}

bool MpSession::IsHeadlessMatchEnded() {
    return g_headlessMatch && g_headlessMatchEndedFlag.load(std::memory_order_acquire);
}

void MpSession::FlushHeadlessResult() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    PersistHeadlessResultLocked();
}

bool MpSession::OnLocalPauseRequested(int32_t mode, int32_t& outTargetMode, std::string& outActor) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsConnected() || g_arenaVictoryLogged) {
        g_lastKnownPauseMode = mode;
        outTargetMode = mode;
        outActor.clear();
        return true;
    }
    const uint64_t nowMs = GetTickCount64();
    const PauseDecision dec = g_pauseController.RequestLocalSetMode(
        nowMs, mode, g_playerName, g_transport->IsHost());
    if (!dec.accepted) {
        if (dec.rejectReason && std::strcmp(dec.rejectReason, "cooldown") == 0) {
            MP_LOG_INFO("[SYNC] Suppressed rapid local pause toggle -> %s (cooldown %llums left)",
                        PauseModeLabel(mode),
                        static_cast<unsigned long long>(g_pauseController.GetCooldownRemainingMs(nowMs)));
            outTargetMode = dec.targetMode;
            outActor.clear();
            return false;
        }
        outTargetMode = mode;
        outActor = g_pauseController.GetLastActorName();
        return true;
    }
    g_lastPauseBy = g_pauseController.GetLastActorName();
    g_lastKnownPauseMode = dec.targetMode;
    outTargetMode = dec.targetMode;
    outActor = g_lastPauseBy;
    if (dec.shouldSendPacket) {
        MP_LOG_INFO("[SYNC] Pause/Speed -> %s (by %s)", PauseModeLabel(dec.targetMode), g_lastPauseBy.c_str());
        BroadcastSetPause(dec.targetMode, g_lastPauseBy, 0);
    }
    return true;
}

void MpSession::OnLocalClientOrder(OrderType type, uint32_t shipId, uint32_t targetId, const float destPos[3], uint32_t moveFlags) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    Action act{};
    act.op = PendingOp::SendOrder;
    act.orderType = type;
    act.shipId = shipId;
    act.targetId = targetId;
    act.destPos[0] = destPos[0];
    act.destPos[1] = destPos[1];
    act.destPos[2] = destPos[2];
    act.moveFlags = moveFlags;
    g_pendingActions.push_back(act);
    ++g_ordersForwarded;
}

void MpSession::OnHostOrderExecuted(OrderType type, uint32_t shipId, uint32_t targetId, const float destPos[3], uint32_t moveFlags) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    Action act{};
    act.op = PendingOp::SendOrder;
    act.orderType = type;
    act.shipId = shipId;
    act.targetId = targetId;
    act.destPos[0] = destPos[0];
    act.destPos[1] = destPos[1];
    act.destPos[2] = destPos[2];
    act.moveFlags = moveFlags;
    g_pendingActions.push_back(act);
    ++g_ordersForwarded;
}

void MpSession::OnLocalClientRoundPatrol(const MsgRoundPatrolOrder& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    Action act{};
    act.op = PendingOp::SendRoundPatrol;
    act.roundPatrolMsg = msg;
    g_pendingActions.push_back(act);
    ++g_ordersForwarded;
}

void MpSession::OnHostRoundPatrolExecuted(const MsgRoundPatrolOrder& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    Action act{};
    act.op = PendingOp::SendRoundPatrol;
    act.roundPatrolMsg = msg;
    g_pendingActions.push_back(act);
    ++g_ordersForwarded;
}

void MpSession::OnLocalShipStanceChanged(StanceKind kind, uint32_t shipId, uint8_t slotIndex, int32_t value) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    Action act{};
    act.op = PendingOp::SendShipStance;
    act.stanceMsg.hdr = { MsgType::ShipStanceSync, 0, kProtocolVersion };
    act.stanceMsg.kind = kind;
    act.stanceMsg.slotIndex = slotIndex;
    act.stanceMsg.shipId = shipId;
    act.stanceMsg.value = value;
    g_pendingActions.push_back(act);
    ++g_ordersForwarded;
}

void MpSession::OnHostShipDestroyed(uint32_t netId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    QueueHostShipDestroyedLocked(netId);
}

void MpSession::OnHostWeaponShot(const MsgWeaponShot& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) {
        return;
    }
    g_transport->Broadcast(EnetTransport::kChanUnreliable, &msg, sizeof(msg), false);
    ++g_shotsSynced;
}

void MpSession::OnHostMissileLaunch(const MsgMissileLaunch& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) {
        return;
    }
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
    ++g_shotsSynced;
    g_lastCombatHudSyncMs.store(0, std::memory_order_release);
}

void MpSession::OnLocalClientSpecial(uint32_t casterNetId, uint32_t targetNetId, uint32_t actionType, bool isComplex) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || g_transport->IsHost() || !g_transport->IsConnected()) {
        return;
    }
    Action act{};
    act.op = PendingOp::SendSpecial;
    act.shipId = casterNetId;
    act.targetId = targetNetId;
    act.specialType = actionType;
    act.specialIsComplex = isComplex;
    g_pendingActions.push_back(act);
    MP_LOG_INFO("[SPECIAL] Local client cast type=%u caster=#%u target=#%u (complex=%u)",
                actionType, casterNetId, targetNetId, isComplex ? 1u : 0u);
}

void MpSession::OnHostSpecialExecuted(uint32_t casterNetId, uint32_t targetNetId, uint32_t actionType, bool isComplex) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) {
        return;
    }
    Action act{};
    act.op = PendingOp::SendSpecial;
    act.shipId = casterNetId;
    act.targetId = targetNetId;
    act.specialType = actionType;
    act.specialIsComplex = isComplex;
    g_pendingActions.push_back(act);
    g_lastCombatHudSyncMs.store(0, std::memory_order_release);
    MP_LOG_INFO("[SPECIAL] Host cast type=%u caster=#%u target=#%u (complex=%u)",
                actionType, casterNetId, targetNetId, isComplex ? 1u : 0u);
}

void MpSession::OnLocalHangarClosed(bool wasDockedAtShop) {
    g_pendingSendLocalLoadouts.store(true, std::memory_order_release);
    if (wasDockedAtShop) {
        g_pendingSendShopStockDeltas.store(true, std::memory_order_release);
    }
}

void MpSession::TickOnGameThread() {
    bool applyPause = false;
    int32_t pauseMode = 0;
    std::string pauseActor;
    bool restorePauseHud = false;
    bool spawnArena = false;
    uint32_t spawnSeq = 0;
    ArenaPreset spawnPreset = ArenaPreset::Fighters4v4;
    float spawnCenter[3] = { 0.0f, 0.0f, 0.0f };
    bool spawnCustom = false;
    uint32_t customSeq = 0;
    ArenaPreset customPreset = ArenaPreset::CoopCustomHangar;
    float customCenter[3] = { 0.0f, 0.0f, 0.0f };
    PlayerFleetConfig customP1{};
    PlayerFleetConfig customP2{};
    bool spawnCoopWave = false;
    uint32_t waveSeq = 0;
    uint32_t waveNum = 0;
    float waveCenter[3] = { 0.0f, 0.0f, 0.0f };
    bool syncOn = false;
    bool arenaOnly = false;
    ArenaPreset curPreset = ArenaPreset::Fighters4v4;
    bool isHost = false;
    bool isConnected = false;
    bool clearClientOrders = false;
    std::vector<MsgPlayerOrder> remoteOrders;
    std::vector<MsgRoundPatrolOrder> remoteRoundPatrols;
    std::vector<MsgShipStanceSync> remoteStances;
    std::vector<MsgShipCombatHudSync> pendingCombatHud;
    std::vector<std::pair<uint32_t, float>> pendingPilotXp;
    std::vector<MsgPilotPerkSync> pendingPilotPerks;
    std::vector<MsgUseSpecial> remoteSpecials;
    std::vector<uint32_t> pendingKills;
    std::vector<MsgWeaponShot> clientShots;
    std::vector<MsgMissileLaunch> clientMissiles;
    std::vector<void*> lootRemovals;
    std::vector<MsgLootSpawn> clientLootSpawns;
    std::vector<MsgShipLoadoutSync> remoteLoadouts;
    std::vector<MsgStationStockDelta> remoteShopDeltas;
    std::vector<MsgFlightSync> remoteFlights;
    std::vector<MsgRescuePodSpawn> clientPodSpawns;
    std::vector<MsgRescuePodPickupReq> hostPodPickupReqs;
    std::vector<MsgRescuePodPickedUp> clientPodPickups;
    std::vector<MsgRescuePodDestroyed> clientPodDestroys;
    std::vector<MsgCampaignSaveHeader> campaignSaveHeaders;
    std::vector<IncomingCampaignSave> campaignSaves;
    std::vector<MsgCampaignLaunchContract> campaignLaunches;
    std::vector<MsgCampaignSpawnWave> campaignWaves;
    std::vector<MsgCampaignContractResult> campaignResults;
    std::vector<int32_t> clientCreditsUpdates;
    std::vector<std::string> screenMessages;
    bool hudPartnerLeft = false;
    std::string hudDisconnectedName;
    bool campaignDisconnected = false;
    bool campaignConnectSync = false;
    bool campaignPartnerRetreat = false;
    std::string campaignHostLaunchId;
    uint32_t customBudget = kDefaultBudgetCredits;
    int32_t creditDelta = 0;

    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (g_pendingCampaignConnectSync) {
            campaignConnectSync = true;
            g_pendingCampaignConnectSync = false;
        }
        if (g_pendingCampaignPartnerRetreat) {
            campaignPartnerRetreat = true;
            g_pendingCampaignPartnerRetreat = false;
        }
        if (!g_pendingCampaignHostLaunchId.empty()) {
            campaignHostLaunchId = std::move(g_pendingCampaignHostLaunchId);
            g_pendingCampaignHostLaunchId.clear();
        }
        customBudget = g_budgetCredits;
        if (g_pendingGameCreditDelta != 0) {
            creditDelta = g_pendingGameCreditDelta;
            g_pendingGameCreditDelta = 0;
        }
        if (!g_pendingRemoteFlights.empty()) {
            remoteFlights = std::move(g_pendingRemoteFlights);
            g_pendingRemoteFlights.clear();
        }
        if (!g_pendingRemoteLoadouts.empty()) {
            remoteLoadouts = std::move(g_pendingRemoteLoadouts);
            g_pendingRemoteLoadouts.clear();
        }
        if (!g_pendingRemoteShopDeltas.empty()) {
            remoteShopDeltas = std::move(g_pendingRemoteShopDeltas);
            g_pendingRemoteShopDeltas.clear();
        }
        if (g_pendingRestorePauseHud) {
            restorePauseHud = true;
            g_pendingRestorePauseHud = false;
        }
        if (g_hasPendingGamePause) {
            applyPause = true;
            pauseMode = g_pendingGamePauseMode;
            pauseActor = g_pendingGamePauseActor;
            g_pendingGamePauseActor.clear();
            g_hasPendingGamePause = false;
        }
        if (g_hasPendingArenaSpawn && (g_headlessMatch || MpHooks::MenuLaunchSpawnGate())) {
            spawnArena = true;
            spawnSeq = g_pendingArenaSeq;
            spawnPreset = g_pendingArenaPreset;
            spawnCenter[0] = g_pendingArenaCenter[0];
            spawnCenter[1] = g_pendingArenaCenter[1];
            spawnCenter[2] = g_pendingArenaCenter[2];
            g_hasPendingArenaSpawn = false;
        }
        if (g_hasPendingCustomSpawn && (g_headlessMatch || MpHooks::MenuLaunchSpawnGate())) {
            spawnCustom = true;
            customSeq = g_pendingCustomSeq;
            customPreset = g_pendingCustomPreset;
            customCenter[0] = g_pendingCustomCenter[0];
            customCenter[1] = g_pendingCustomCenter[1];
            customCenter[2] = g_pendingCustomCenter[2];
            customP1 = g_pendingP1Fleet;
            customP2 = g_pendingP2Fleet;
            g_hasPendingCustomSpawn = false;
        }
        if (g_hasPendingCoopWave) {
            spawnCoopWave = true;
            waveSeq = g_pendingCoopWaveSeq;
            waveNum = g_pendingCoopWaveNum;
            waveCenter[0] = g_pendingCoopWaveCenter[0];
            waveCenter[1] = g_pendingCoopWaveCenter[1];
            waveCenter[2] = g_pendingCoopWaveCenter[2];
            g_hasPendingCoopWave = false;
        }
        syncOn = g_syncEnabled;
        arenaOnly = g_arenaMode;
        curPreset = g_arenaPreset;
        isHost = g_transport && g_transport->IsHost();
        isConnected = g_transport && g_transport->IsConnected();
        if (!isHost && g_clearClientOrdersOnSync) {
            clearClientOrders = true;
            g_clearClientOrdersOnSync = false;
        }
        if (!g_pendingRemoteOrders.empty()) {
            remoteOrders = std::move(g_pendingRemoteOrders);
            g_pendingRemoteOrders.clear();
        }
        if (!g_pendingRemoteRoundPatrols.empty()) {
            remoteRoundPatrols = std::move(g_pendingRemoteRoundPatrols);
            g_pendingRemoteRoundPatrols.clear();
        }
        if (!g_pendingRemoteStances.empty()) {
            remoteStances = std::move(g_pendingRemoteStances);
            g_pendingRemoteStances.clear();
        }
        if (!isHost && !g_pendingRemoteCombatHud.empty()) {
            pendingCombatHud.reserve(g_pendingRemoteCombatHud.size());
            for (const auto& kv : g_pendingRemoteCombatHud) {
                pendingCombatHud.push_back(kv.second);
            }
            g_pendingRemoteCombatHud.clear();
        }
        if (!isHost && !g_pendingRemotePilotXp.empty()) {
            pendingPilotXp.reserve(g_pendingRemotePilotXp.size());
            for (const auto& kv : g_pendingRemotePilotXp) {
                pendingPilotXp.emplace_back(kv.first, kv.second);
            }
            g_pendingRemotePilotXp.clear();
        }
        if (!g_pendingRemotePilotPerks.empty()) {
            pendingPilotPerks = std::move(g_pendingRemotePilotPerks);
            g_pendingRemotePilotPerks.clear();
        }
        if (!g_pendingRemoteSpecials.empty()) {
            remoteSpecials = std::move(g_pendingRemoteSpecials);
            g_pendingRemoteSpecials.clear();
        }
        if (!isHost && !g_pendingClientKills.empty()) {
            pendingKills = std::move(g_pendingClientKills);
            g_pendingClientKills.clear();
        }
        if (!isHost && !g_pendingClientShots.empty()) {
            clientShots = std::move(g_pendingClientShots);
            g_pendingClientShots.clear();
        }
        if (!isHost && !g_pendingClientMissiles.empty()) {
            clientMissiles = std::move(g_pendingClientMissiles);
            g_pendingClientMissiles.clear();
        }
        if (!g_pendingLootRemovals.empty()) {
            lootRemovals = std::move(g_pendingLootRemovals);
            g_pendingLootRemovals.clear();
        }
        if (!isHost && !g_pendingClientLootSpawns.empty()) {
            clientLootSpawns = std::move(g_pendingClientLootSpawns);
            g_pendingClientLootSpawns.clear();
        }
        if (!isHost && !g_pendingClientPodSpawns.empty()) {
            clientPodSpawns = std::move(g_pendingClientPodSpawns);
            g_pendingClientPodSpawns.clear();
        }
        if (isHost && !g_pendingHostPodPickupReqs.empty()) {
            hostPodPickupReqs = std::move(g_pendingHostPodPickupReqs);
            g_pendingHostPodPickupReqs.clear();
        }
        if (!isHost && !g_pendingClientPodPickups.empty()) {
            clientPodPickups = std::move(g_pendingClientPodPickups);
            g_pendingClientPodPickups.clear();
        }
        if (!isHost && !g_pendingClientPodDestroys.empty()) {
            clientPodDestroys = std::move(g_pendingClientPodDestroys);
            g_pendingClientPodDestroys.clear();
        }
        if (!g_pendingCampaignSaveHeaders.empty()) {
            campaignSaveHeaders = std::move(g_pendingCampaignSaveHeaders);
            g_pendingCampaignSaveHeaders.clear();
        }
        if (!g_pendingCampaignSaves.empty()) {
            campaignSaves = std::move(g_pendingCampaignSaves);
            g_pendingCampaignSaves.clear();
        }
        if (!isHost && !g_pendingCampaignLaunches.empty()) {
            campaignLaunches = std::move(g_pendingCampaignLaunches);
            g_pendingCampaignLaunches.clear();
        }
        if (!isHost && !g_pendingCampaignWaves.empty()) {
            campaignWaves = std::move(g_pendingCampaignWaves);
            g_pendingCampaignWaves.clear();
        }
        if (!isHost && !g_pendingCampaignResults.empty()) {
            campaignResults = std::move(g_pendingCampaignResults);
            g_pendingCampaignResults.clear();
        }
        if (isHost && !g_pendingClientCredits.empty()) {
            clientCreditsUpdates = std::move(g_pendingClientCredits);
            g_pendingClientCredits.clear();
        }
        if (!g_pendingScreenMessages.empty()) {
            screenMessages.assign(g_pendingScreenMessages.begin(), g_pendingScreenMessages.end());
            g_pendingScreenMessages.clear();
        }
        if (g_pendingHudPartnerLeft) {
            hudPartnerLeft = true;
            g_pendingHudPartnerLeft = false;
        }
        if (!g_pendingHudDisconnectedName.empty()) {
            hudDisconnectedName = std::move(g_pendingHudDisconnectedName);
            g_pendingHudDisconnectedName.clear();
        }
        if (g_pendingCampaignDisconnected) {
            campaignDisconnected = true;
            g_pendingCampaignDisconnected = false;
        }
    }

    if (campaignDisconnected) {
        CampaignHooks::OnPeerDisconnected();
    }
    if (hudPartnerLeft || !hudDisconnectedName.empty()) {
        lobby::DetectLanguage();
        if (hudPartnerLeft) {
            MpHooks::ShowInGameMessage(std::string("[MP] ") + lobby::Tr(lobby::Text::PartnerLeft), 7.0f);
        }
        if (!hudDisconnectedName.empty()) {
            MpHooks::ShowInGameMessage(std::string("[MP] ") + hudDisconnectedName + ": " +
                                       lobby::Tr(lobby::Text::PartnerDisconnected), 7.0f);
        }
    }
    for (const auto& msg : screenMessages) {
        MpHooks::ShowInGameMessage(msg, 7.0f);
    }

    if (restorePauseHud) {
        MpHooks::RestorePauseHudLabels();
    }
    if (applyPause) {
        MpHooks::ApplyRemotePause(pauseMode, pauseActor.empty() ? nullptr : pauseActor.c_str());
    }

    // Headless handoff match auto-launch once BOTH games have finished loading mp_arena
    if (MpHooks::IsArenaReadyForSpawn()) {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (g_headlessMatch) {
            if (!g_localMapReady) {
                g_localMapReady = true;
                MP_LOG_INFO("[MATCH] Local mp_arena loaded — waiting for partner...");
                g_pendingActions.push_back({ PendingOp::SendMatchReady });
            }
            if (isHost && isConnected && g_localMapReady && g_remoteMapReady && !g_headlessLaunched) {
                g_headlessLaunched = true;
                const ArenaPreset preset = ClampCustomMode(g_handoff.preset);
                g_customMode = preset;
                g_arenaSeq = (g_handoff.arenaSeq > 0u) ? g_handoff.arenaSeq : 1u;
                g_arenaPreset = preset;
                g_arenaMode = true;
                g_syncEnabled = true;
                arenaOnly = true;
                syncOn = true;
                curPreset = preset;
                ResetCombatStateLocked();
                g_currentArenaCenter[0] = 0.0f;
                g_currentArenaCenter[1] = 0.0f;
                g_currentArenaCenter[2] = 0.0f;
                spawnCustom = true;
                customSeq = g_arenaSeq;
                customPreset = preset;
                customCenter[0] = 0.0f;
                customCenter[1] = 0.0f;
                customCenter[2] = 0.0f;
                customP1 = g_handoff.p1Fleet;
                customP2 = g_handoff.p2Fleet;
                FormatFightBannerLocked();
                RefreshHookFlagsLocked();
                MP_LOG_INFO("[MATCH] Both players loaded! Auto-spawning custom fleets #%u", g_arenaSeq);
                BroadcastLaunchCustomLocked(g_arenaSeq, preset, customCenter, customP1, customP2);
            }
        }
    }

    const ULONGLONG now = GetTickCount64();

    if (spawnArena) {
        MpHooks::ResetDockingStationState();
        if (MpHooks::SpawnSkirmishArena(spawnSeq, spawnPreset, isHost, spawnCenter) && isHost) {
            StopFleet2ShipsOnHost();
        }
        MpHooks::SetPlayerCreditsNative(15000u);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            ResetCombatStateLocked();
            if (isHost && IsCoopPreset(spawnPreset)) {
                g_coopNextWaveAtMs = now + 8000;
            }
        }
        if (IsCoopPreset(spawnPreset)) {
            MpHooks::TriggerCoopScenarioEvent(CoopScenarioEvent::IntroBriefing);
        }
    }

    if (spawnCustom) {
        MpHooks::ResetDockingStationState();
        if (MpHooks::SpawnCustomMatch(customSeq, customPreset, isHost, customCenter, customP1, customP2) && isHost) {
            StopFleet2ShipsOnHost();
        }
        const PlayerFleetConfig& localCfg = isHost ? customP1 : customP2;
        const uint32_t spent = ComputeFleetCost(localCfg);
        const uint32_t remaining = (customBudget > spent) ? (customBudget - spent) : 0u;
        MpHooks::SetPlayerCreditsNative(remaining);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            ResetCombatStateLocked();
            if (isHost && IsCoopPreset(customPreset)) {
                g_coopNextWaveAtMs = now + 8000;
            }
        }
        if (IsCoopPreset(customPreset)) {
            MpHooks::TriggerCoopScenarioEvent(CoopScenarioEvent::IntroBriefing);
        }
    }

    if (creditDelta != 0) {
        MpHooks::AddPlayerCreditsNative(creditDelta);
    }

    if (syncOn && isHost && isConnected && arenaOnly && IsCoopPreset(curPreset) && !IsCampaignPreset(curPreset) && !spawnCoopWave) {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (!g_arenaVictoryLogged && g_coopNextWaveAtMs != 0 && now >= g_coopNextWaveAtMs && g_coopWave < kCoopMaxWaves) {
            g_coopNextWaveAtMs = 0;
            ++g_coopWave;
            g_coopWaveHadPirates = false;
            spawnCoopWave = true;
            waveSeq = g_arenaSeq;
            waveNum = g_coopWave;
            waveCenter[0] = g_currentArenaCenter[0];
            waveCenter[1] = g_currentArenaCenter[1];
            waveCenter[2] = g_currentArenaCenter[2];
            char banner[192] = {};
            std::snprintf(banner, sizeof(banner),
                          "CO-OP WAVE %u/%u - DEFEND BOTH MOTHERSHIPS!",
                          g_coopWave, kCoopMaxWaves);
            g_matchBanner = banner;
            MP_LOG_INFO("[CO-OP] Spawning Pirate Wave %u/%u!", g_coopWave, kCoopMaxWaves);
            BroadcastCoopWave(g_arenaSeq, g_coopWave, g_currentArenaCenter);
        }
    }

    if (spawnCoopWave) {
        if (MpHooks::SpawnCoopPirateWave(waveSeq, waveNum, isHost, waveCenter)) {
            CoopScenarioEvent waveEvt = CoopScenarioEvent::Wave1Start;
            if (waveNum == 2u)      waveEvt = CoopScenarioEvent::Wave2Start;
            else if (waveNum == 3u) waveEvt = CoopScenarioEvent::Wave3Start;
            else if (waveNum == 4u) waveEvt = CoopScenarioEvent::Wave4Start;
            else if (waveNum >= 5u) waveEvt = CoopScenarioEvent::Wave5Start;
            MpHooks::TriggerCoopScenarioEvent(waveEvt, waveNum);
        }
    }

    // Apply queued loot removals & client loot spawns
    for (void* remPtr : lootRemovals) {
        MpHooks::RemoveLootContainer(remPtr);
    }
    if (!isHost && !spawnArena && !spawnCustom && !clientLootSpawns.empty()) {
        for (const auto& sp : clientLootSpawns) {
            const char* modName = sp.moduleName[0] ? sp.moduleName : "Cargo_crate";
            void* ptr = MpHooks::SpawnSyncedLootContainer(modName, sp.pos);
            if (!ptr) continue;

            bool keepPtr = false;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                if (g_collectedLootIds.count(sp.lootId) == 0 && g_lootById.count(sp.lootId) == 0) {
                    TrackedLoot tl{};
                    tl.lootId = sp.lootId;
                    tl.ptr = ptr;
                    tl.creditValue = sp.creditValue;
                    tl.moduleName = modName;
                    tl.pickupRequested = false;
                    tl.spawnTickMs = now;
                    g_lootById[sp.lootId] = tl;
                    g_lootIdByPtr[ptr] = sp.lootId;
                    keepPtr = true;
                }
            }
            if (!keepPtr) {
                MpHooks::RemoveLootContainer(ptr);
            }
        }
    }

    // Apply queued RescuePod network events on the game thread
    if (!spawnArena && !spawnCustom) {
        if (!isHost) {
            for (const auto& sp : clientPodSpawns) {
                EscapePodHooks::SpawnClientProxyPod(sp.podNetId, sp.ownerTeam, sp.pilotId, sp.pos);
            }
            for (const auto& pu : clientPodPickups) {
                EscapePodHooks::OnClientRemotePodPickedUp(pu.podNetId, pu.collectorNetId, pu.pilotId);
            }
            for (const auto& pd : clientPodDestroys) {
                EscapePodHooks::OnClientRemotePodDestroyed(pd.podNetId, pd.pilotId);
            }
        } else {
            for (const auto& req : hostPodPickupReqs) {
                EscapePodHooks::HandleHostRemotePickup(req.podNetId, req.collectorNetId);
            }
        }
    }

    if (campaignConnectSync) {
        CampaignHooks::SyncSaveToConnectedClient();
    }
    if (campaignPartnerRetreat) {
        if (CampaignHooks::IsContractActive()) {
            CampaignHooks::RequestRetreat();
        }
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (g_arenaMode) {
            EndMatchLocked();
            g_partnerLeftMatch = true;
            g_matchAborted.store(true, std::memory_order_release);
            g_pendingHudPartnerLeft = true;
        }
    }
    if (!campaignHostLaunchId.empty()) {
        CampaignHooks::StartContract(campaignHostLaunchId, CampaignHooks::GetDefaultCampaignSavePath(), true);
    }

    // Apply queued Co-op Campaign network events on the game thread
    for (const auto& h : campaignSaveHeaders) {
        CampaignHooks::OnRemoteCampaignSaveHeader(h);
    }
    for (const auto& sv : campaignSaves) {
        CampaignHooks::OnRemoteCampaignSaveReceived(sv.revision, sv.data);
    }
    for (const auto& lc : campaignLaunches) {
        CampaignHooks::OnRemoteContractLaunch(lc.contractId, lc.levelName, lc.revision, lc.contentHash);
    }
    for (const auto& wv : campaignWaves) {
        CampaignHooks::OnRemoteCampaignSpawnWave(wv.contractId, wv.waveIndex);
    }
    for (const auto& rs : campaignResults) {
        CampaignHooks::OnRemoteContractResult(rs.victory != 0u, rs.newRevision, rs.rewardEach, rs.contractId);
    }
    for (int32_t cr : clientCreditsUpdates) {
        CampaignHooks::OnRemoteClientCredits(cr);
    }

    // Apply remote flight group merges/splits before executing orders
    if (!remoteFlights.empty() && !spawnArena && !spawnCustom) {
        for (const auto& msg : remoteFlights) {
            std::vector<uint32_t> members;
            members.reserve(msg.memberCount);
            for (uint8_t i = 0; i < msg.memberCount && i < kMaxSyncedFlightMembers; ++i) {
                if (msg.memberNetIds[i] != 0u) {
                    members.push_back(msg.memberNetIds[i]);
                }
            }
            MpHooks::ApplyRemoteFlightGroup(members);
        }
    }

    // 1. Clear stale pre-sync orders on Client & execute incoming orders
    if (clearClientOrders || !remoteOrders.empty() || !remoteRoundPatrols.empty() || !remoteStances.empty()) {
        std::unordered_map<uint32_t, void*> entityMap;
        MpHooks::BuildEntityMap(entityMap, arenaOnly);

        if (clearClientOrders) {
            const float zero[3] = { 0.0f, 0.0f, 0.0f };
            for (const auto& [id, shipPtr] : entityMap) {
                (void)id;
                if (MpHooks::IsFlightLeader(shipPtr)) {
                    MpHooks::ExecuteRemoteOrder(shipPtr, OrderType::Stop, nullptr, zero, 1u);
                }
            }
        }

        for (const auto& ord : remoteOrders) {
            auto shipIt = entityMap.find(ord.shipId);
            if (shipIt == entityMap.end()) {
                if (isHost) {
                    MP_LOG_INFO("[ORDER] Dropped order type=%u ship=#%u target=#%u (ship not found)",
                                static_cast<unsigned>(ord.orderType), ord.shipId, ord.targetId);
                }
                continue;
            }
            if (ord.orderType == OrderType::Undock) {
                if (isHost && MpHooks::ForceUndockShipNative(ord.shipId, shipIt->second)) {
                    MP_LOG_INFO("[ORDER] Ship #%u -> Undock from #%u", ord.shipId, ord.targetId);
                    g_lastSnapshotSendMs = 0;
                }
                continue;
            }
            void* targetPtr = nullptr;
            if (ord.orderType == OrderType::Attack ||
                ord.orderType == OrderType::AttackMissile ||
                ord.orderType == OrderType::Escort ||
                ord.orderType == OrderType::Dock) {
                auto tgtIt = entityMap.find(ord.targetId);
                if (tgtIt == entityMap.end()) {
                    if (isHost) {
                        MP_LOG_INFO("[ORDER] Dropped order type=%u ship=#%u target=#%u (target not found)",
                                    static_cast<unsigned>(ord.orderType), ord.shipId, ord.targetId);
                    }
                    continue;
                }
                targetPtr = tgtIt->second;
            }
            if (MpHooks::ExecuteRemoteOrder(shipIt->second, ord.orderType, targetPtr, ord.destPos, ord.moveFlags)) {
                if (isHost) {
                    if (ord.orderType != OrderType::Dock) {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        Action act{};
                        act.op = PendingOp::SendOrder;
                        act.orderType = ord.orderType;
                        act.shipId = ord.shipId;
                        act.targetId = ord.targetId;
                        act.destPos[0] = ord.destPos[0];
                        act.destPos[1] = ord.destPos[1];
                        act.destPos[2] = ord.destPos[2];
                        act.moveFlags = ord.moveFlags;
                        g_pendingActions.push_back(act);
                        ++g_ordersForwarded;
                    }
                    if (ord.orderType == OrderType::Move) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> Move (%.0f, %.0f, %.0f)",
                                    ord.shipId, ord.destPos[0], ord.destPos[1], ord.destPos[2]);
                    } else if (ord.orderType == OrderType::Attack) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> Attack #%u", ord.shipId, ord.targetId);
                    } else if (ord.orderType == OrderType::AttackMissile) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> AttackMissile #%u", ord.shipId, ord.targetId);
                    } else if (ord.orderType == OrderType::Escort) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> Escort #%u", ord.shipId, ord.targetId);
                    } else if (ord.orderType == OrderType::Dock) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> Dock #%u", ord.shipId, ord.targetId);
                    } else if (ord.orderType == OrderType::ComeToPortal) {
                        MP_LOG_INFO("[ORDER] Ship #%u -> ComeToPortal (%.0f, %.0f, %.0f)",
                                    ord.shipId, ord.destPos[0], ord.destPos[1], ord.destPos[2]);
                    } else {
                        MP_LOG_INFO("[ORDER] Ship #%u -> %s", ord.shipId, ord.moveFlags == 0u ? "Hold" : "Stop");
                    }
                }
            }
        }

        for (const auto& patrol : remoteRoundPatrols) {
            auto shipIt = entityMap.find(patrol.shipId);
            if (shipIt == entityMap.end()) {
                if (isHost) {
                    MP_LOG_INFO("[ORDER] Dropped RoundPatrol ship=#%u (ship not found)", patrol.shipId);
                }
                continue;
            }
            if (MpHooks::ExecuteRemoteRoundPatrol(shipIt->second, patrol)) {
                if (isHost) {
                    {
                        std::lock_guard<std::mutex> lock(g_stateMutex);
                        Action act{};
                        act.op = PendingOp::SendRoundPatrol;
                        act.roundPatrolMsg = patrol;
                        g_pendingActions.push_back(act);
                        ++g_ordersForwarded;
                    }
                    MP_LOG_INFO("[ORDER] Ship #%u -> RoundPatrol (%u waypoints)",
                                patrol.shipId, static_cast<unsigned>(patrol.waypointCount));
                }
            }
        }

        for (const auto& st : remoteStances) {
            auto shipIt = entityMap.find(st.shipId);
            if (shipIt == entityMap.end()) {
                if (isHost) {
                    MP_LOG_INFO("[STANCE] Dropped kind=%u ship=#%u (ship not found)",
                                static_cast<unsigned>(st.kind), st.shipId);
                }
                continue;
            }
            bool applied = false;
            if (st.kind == StanceKind::WingRole) {
                applied = MpHooks::ApplyRemoteWingRole(shipIt->second, st.value);
            } else if (st.kind == StanceKind::WeaponToggle) {
                applied = MpHooks::ApplyRemoteWeaponToggle(shipIt->second, st.slotIndex, st.value != 0);
            }
            if (applied && isHost) {
                {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    Action act{};
                    act.op = PendingOp::SendShipStance;
                    act.stanceMsg = st;
                    g_pendingActions.push_back(act);
                    ++g_ordersForwarded;
                }
                if (st.kind == StanceKind::WingRole) {
                    MP_LOG_INFO("[STANCE] Ship #%u -> WingRole %d", st.shipId, st.value);
                } else {
                    MP_LOG_INFO("[STANCE] Ship #%u -> WeaponSlot %u %s",
                                st.shipId, static_cast<unsigned>(st.slotIndex), st.value ? "ON" : "OFF");
                }
            }
        }
    }

    // 1b. Execute queued remote Special Actions
    if (!remoteSpecials.empty()) {
        std::unordered_map<uint32_t, void*> entityMap;
        MpHooks::BuildEntityMap(entityMap, arenaOnly);

        bool anyHostSpecialApplied = false;
        for (const auto& sp : remoteSpecials) {
            auto casterIt = entityMap.find(sp.casterNetId);
            if (casterIt == entityMap.end()) {
                MP_LOG_INFO("[SPECIAL] Dropped type=%u caster=#%u target=#%u (caster not found)",
                            sp.actionType, sp.casterNetId, sp.targetNetId);
                continue;
            }
            void* targetPtr = nullptr;
            if (sp.isComplex != 0u) {
                auto targetIt = entityMap.find(sp.targetNetId);
                if (targetIt == entityMap.end()) {
                    MP_LOG_INFO("[SPECIAL] Dropped type=%u caster=#%u target=#%u (target not found)",
                                sp.actionType, sp.casterNetId, sp.targetNetId);
                    continue;
                }
                targetPtr = targetIt->second;
            }
            const bool applied = MpHooks::ExecuteRemoteSpecial(
                casterIt->second, targetPtr, sp.actionType, sp.isComplex != 0u, !isHost);
            MP_LOG_INFO("[SPECIAL] %s executed type=%u caster=#%u target=#%u -> %s",
                        isHost ? "Host" : "Client",
                        sp.actionType, sp.casterNetId, sp.targetNetId,
                        applied ? "OK" : "FAILED");
            if (isHost && applied) {
                anyHostSpecialApplied = true;
            }
        }
        if (anyHostSpecialApplied) {
            g_lastSnapshotSendMs = 0; // force immediate 20 Hz snapshot push with updated shield/state
            g_lastCombatHudSyncMs.store(0, std::memory_order_release);
        }
    }

    if (!isHost && syncOn && !pendingCombatHud.empty()) {
        std::unordered_map<uint32_t, void*> entityMap;
        MpHooks::BuildEntityMap(entityMap, arenaOnly);
        for (const auto& hud : pendingCombatHud) {
            auto shipIt = entityMap.find(hud.shipId);
            if (shipIt != entityMap.end()) {
                MpHooks::ApplyRemoteShipCombatHudState(shipIt->second, hud);
            }
        }
    } else if (isHost && syncOn && isConnected && !spawnArena && !spawnCustom) {
        const ULONGLONG nowHud = GetTickCount64();
        const ULONGLONG lastHud = g_lastCombatHudSyncMs.load(std::memory_order_acquire);
        if (lastHud == 0 || (nowHud - lastHud) >= 250u) {
            g_lastCombatHudSyncMs.store(nowHud, std::memory_order_release);
            std::unordered_map<uint32_t, void*> entityMap;
            MpHooks::BuildEntityMap(entityMap, arenaOnly);
            std::vector<Action> hudActs;
            for (const auto& kv : entityMap) {
                MsgShipCombatHudSync cur{};
                if (!MpHooks::CollectShipCombatHudState(kv.second, kv.first, cur)) {
                    continue;
                }
                auto prevIt = g_lastSentCombatHud.find(kv.first);
                if (prevIt == g_lastSentCombatHud.end() || CombatHudChanged(prevIt->second, cur)) {
                    g_lastSentCombatHud[kv.first] = cur;
                    Action act{};
                    act.op = PendingOp::SendShipCombatHud;
                    act.combatHudMsg = cur;
                    hudActs.push_back(act);
                }
            }
            if (!hudActs.empty()) {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                for (const auto& act : hudActs) {
                    g_pendingActions.push_back(act);
                }
            }
        }
    }

    if (syncOn && (!pendingPilotXp.empty() || !pendingPilotPerks.empty())) {
        std::unordered_map<uint32_t, void*> entityMap;
        MpHooks::BuildEntityMap(entityMap, arenaOnly);
        for (const auto& [shipId, xp] : pendingPilotXp) {
            auto shipIt = entityMap.find(shipId);
            if (shipIt != entityMap.end()) {
                FleetTransfer::ApplyShipPilotXp(shipIt->second, xp);
            }
        }
        for (const auto& pk : pendingPilotPerks) {
            auto shipIt = entityMap.find(pk.shipId);
            if (shipIt == entityMap.end()) continue;
            bool ok = false;
            if (pk.isUnlearn != 0u) {
                ok = FleetTransfer::UnlearnShipPilotPerk(shipIt->second, pk.perkName, isHost ? -1 : 0);
            } else if (isHost) {
                ok = FleetTransfer::LearnShipPilotPerk(shipIt->second, pk.perkName);
            } else {
                ok = FleetTransfer::GrantShipPilotPerk(shipIt->second, pk.perkName, pk.isActive != 0u);
            }
            if (ok) {
                SeenPilotPerks& seen = g_seenPilotPerks[pk.shipId];
                auto& targetSet = (pk.isActive != 0u) ? seen.active : seen.passive;
                if (pk.isUnlearn != 0u) {
                    targetSet.erase(pk.perkName);
                } else {
                    targetSet.insert(pk.perkName);
                }
                MP_LOG_INFO("[PILOT] %s %s %s perk '%s' on ship #%u",
                            isHost ? "Host" : "Client",
                            pk.isUnlearn ? "unlearned" : "applied",
                            pk.isActive ? "active" : "passive",
                            pk.perkName, pk.shipId);
                if (isHost) {
                    g_lastPilotProgressSyncMs = 0;
                    if (pk.isActive != 0u) {
                        g_lastCombatHudSyncMs.store(0, std::memory_order_release);
                    }
                }
            } else if (isHost) {
                MP_LOG_INFO("[PILOT] Host rejected %s perk '%s' on ship #%u",
                            pk.isUnlearn ? "unlearn" : "learn",
                            pk.perkName, pk.shipId);
            }
        }
    }

    if (syncOn && isConnected && !spawnArena && !spawnCustom) {
        const ULONGLONG nowPilot = GetTickCount64();
        if (g_lastPilotProgressSyncMs == 0 || (nowPilot - g_lastPilotProgressSyncMs) >= 500u) {
            g_lastPilotProgressSyncMs = nowPilot;
            std::unordered_map<uint32_t, void*> entityMap;
            MpHooks::BuildEntityMap(entityMap, arenaOnly);
            std::vector<Action> pilotActs;
            for (const auto& [shipId, shipPtr] : entityMap) {
                const bool ownPerkShip = isHost
                    ? (!arenaOnly || IsFleet1NetId(shipId))
                    : (!arenaOnly || IsFleet2NetId(shipId));
                if (!isHost && !ownPerkShip) continue;
                float xp = 0.0f;
                std::vector<std::string> passivePerks;
                std::vector<std::string> activePerks;
                if (!FleetTransfer::ReadShipPilotProgress(shipPtr, xp, passivePerks, activePerks)) {
                    continue;
                }
                if (isHost && std::isfinite(xp) && xp >= 0.0f) {
                    auto prevIt = g_lastSentPilotXp.find(shipId);
                    if (prevIt == g_lastSentPilotXp.end() || std::fabs(xp - prevIt->second) >= 0.5f) {
                        g_lastSentPilotXp[shipId] = xp;
                        Action act{};
                        act.op = PendingOp::SendPilotXp;
                        act.pilotXpMsg.hdr = { MsgType::PilotXpSync, 0, kProtocolVersion };
                        act.pilotXpMsg.shipId = shipId;
                        act.pilotXpMsg.xp = xp;
                        pilotActs.push_back(act);
                    }
                }
                if (ownPerkShip) {
                    SeenPilotPerks& seen = g_seenPilotPerks[shipId];
                    if (!seen.initialized) {
                        for (const auto& p : passivePerks) seen.passive.insert(p);
                        for (const auto& a : activePerks) seen.active.insert(a);
                        seen.initialized = true;
                    } else {
                        std::unordered_set<std::string> curPassive(passivePerks.begin(), passivePerks.end());
                        std::unordered_set<std::string> curActive(activePerks.begin(), activePerks.end());
                        for (auto it = seen.passive.begin(); it != seen.passive.end(); ) {
                            if (curPassive.find(*it) == curPassive.end()) {
                                Action act{};
                                act.op = PendingOp::SendPilotPerk;
                                act.pilotPerkMsg.hdr = { MsgType::PilotPerkSync, 0, kProtocolVersion };
                                act.pilotPerkMsg.shipId = shipId;
                                act.pilotPerkMsg.isActive = 0u;
                                act.pilotPerkMsg.isUnlearn = 1u;
                                CopyStr(act.pilotPerkMsg.perkName, sizeof(act.pilotPerkMsg.perkName), *it);
                                pilotActs.push_back(act);
                                it = seen.passive.erase(it);
                            } else {
                                ++it;
                            }
                        }
                        for (auto it = seen.active.begin(); it != seen.active.end(); ) {
                            if (curActive.find(*it) == curActive.end()) {
                                Action act{};
                                act.op = PendingOp::SendPilotPerk;
                                act.pilotPerkMsg.hdr = { MsgType::PilotPerkSync, 0, kProtocolVersion };
                                act.pilotPerkMsg.shipId = shipId;
                                act.pilotPerkMsg.isActive = 1u;
                                act.pilotPerkMsg.isUnlearn = 1u;
                                CopyStr(act.pilotPerkMsg.perkName, sizeof(act.pilotPerkMsg.perkName), *it);
                                pilotActs.push_back(act);
                                it = seen.active.erase(it);
                            } else {
                                ++it;
                            }
                        }
                        for (const auto& p : passivePerks) {
                            if (seen.passive.insert(p).second) {
                                Action act{};
                                act.op = PendingOp::SendPilotPerk;
                                act.pilotPerkMsg.hdr = { MsgType::PilotPerkSync, 0, kProtocolVersion };
                                act.pilotPerkMsg.shipId = shipId;
                                act.pilotPerkMsg.isActive = 0u;
                                act.pilotPerkMsg.isUnlearn = 0u;
                                CopyStr(act.pilotPerkMsg.perkName, sizeof(act.pilotPerkMsg.perkName), p);
                                pilotActs.push_back(act);
                            }
                        }
                        for (const auto& a : activePerks) {
                            if (seen.active.insert(a).second) {
                                Action act{};
                                act.op = PendingOp::SendPilotPerk;
                                act.pilotPerkMsg.hdr = { MsgType::PilotPerkSync, 0, kProtocolVersion };
                                act.pilotPerkMsg.shipId = shipId;
                                act.pilotPerkMsg.isActive = 1u;
                                act.pilotPerkMsg.isUnlearn = 0u;
                                CopyStr(act.pilotPerkMsg.perkName, sizeof(act.pilotPerkMsg.perkName), a);
                                pilotActs.push_back(act);
                            }
                        }
                    }
                }
            }
            if (!pilotActs.empty()) {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                for (const auto& act : pilotActs) {
                    g_pendingActions.push_back(act);
                }
            }
        }
    }

    // 1c. Sync ship equipment/module loadouts modified inside in-game Hangar / Station Shop
    if (syncOn && isConnected && arenaOnly && !spawnArena && !spawnCustom) {
        if (g_pendingSendLocalLoadouts.exchange(false, std::memory_order_acq_rel)) {
            MpHooks::ReconcileLocalHangarShips(isHost);
            const uint32_t baseNet = isHost ? 1001u : 2001u;
            std::unordered_set<uint32_t> activeNow;
            std::unordered_set<uint32_t> destroyedCopy;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                destroyedCopy = g_destroyedNetIds;
            }
            std::vector<Action> loadoutActs;
            for (uint32_t netId = baseNet; netId <= baseNet + 6u; ++netId) {
                std::string hull;
                std::string pilotId;
                bool isDocked = false;
                std::vector<std::string> mods;
                if (!MpHooks::CollectShipLoadout(netId, hull, pilotId, isDocked, mods)) {
                    if (netId > baseNet && destroyedCopy.find(netId) == destroyedCopy.end()) {
                        Action remAct{};
                        remAct.op = PendingOp::SendShipLoadout;
                        remAct.loadoutMsg.hdr = { MsgType::ShipLoadoutSync, 0, kProtocolVersion };
                        remAct.loadoutMsg.shipNetId = netId;
                        remAct.loadoutMsg.flags = kLoadoutFlagRemoved;
                        loadoutActs.push_back(remAct);
                    }
                    continue;
                }
                if (netId > baseNet) {
                    activeNow.insert(netId);
                }
                Action act{};
                act.op = PendingOp::SendShipLoadout;
                act.loadoutMsg.hdr = { MsgType::ShipLoadoutSync, 0, kProtocolVersion };
                act.loadoutMsg.shipNetId = netId;
                act.loadoutMsg.flags = isDocked ? kLoadoutFlagDocked : 0u;
                CopyStr(act.loadoutMsg.hullTemplate, sizeof(act.loadoutMsg.hullTemplate), hull);
                CopyStr(act.loadoutMsg.pilotId, sizeof(act.loadoutMsg.pilotId), pilotId);
                const size_t cnt = (std::min)(mods.size(), kMaxSyncedModulesPerShip);
                act.loadoutMsg.moduleCount = static_cast<uint8_t>(cnt);
                for (size_t i = 0; i < cnt; ++i) {
                    CopyStr(act.loadoutMsg.modules[i], sizeof(act.loadoutMsg.modules[i]), mods[i]);
                }
                loadoutActs.push_back(act);
            }
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                for (uint32_t netId : activeNow) {
                    g_destroyedNetIds.erase(netId);
                    g_lastSentCombatHud.erase(netId);
                    g_lastSentPilotXp.erase(netId);
                }
                for (const auto& act : loadoutActs) {
                    g_pendingActions.push_back(act);
                }
            }
            if (!loadoutActs.empty()) {
                MP_LOG_INFO("[LOADOUT] Broadcast %zu local ship loadouts after Hangar close", loadoutActs.size());
            }
        }

        if (g_pendingSendShopStockDeltas.exchange(false, std::memory_order_acq_rel)) {
            const auto deltas = MpHooks::ConsumeLocalShopStockDeltas();
            if (!deltas.empty()) {
                std::vector<Action> stockActs;
                size_t idx = 0;
                while (idx < deltas.size()) {
                    Action act{};
                    act.op = PendingOp::SendStationStockDelta;
                    act.stockDeltaMsg.hdr = { MsgType::StationStockDelta, 0, kProtocolVersion };
                    uint8_t cnt = 0;
                    while (idx < deltas.size() && cnt < kMaxStationStockDeltas) {
                        const auto& d = deltas[idx++];
                        if (d.name.empty() || d.countDelta == 0) continue;
                        auto& e = act.stockDeltaMsg.entries[cnt++];
                        CopyStr(e.itemName, sizeof(e.itemName), d.name);
                        e.countDelta = static_cast<int16_t>(std::clamp(d.countDelta, -32767, 32767));
                        e.isShip = d.isShip ? 1u : 0u;
                    }
                    if (cnt > 0) {
                        act.stockDeltaMsg.entryCount = cnt;
                        stockActs.push_back(act);
                    }
                }
                if (!stockActs.empty()) {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    for (const auto& act : stockActs) {
                        g_pendingActions.push_back(act);
                    }
                }
            }
        }

        if (!remoteLoadouts.empty()) {
            for (const auto& msg : remoteLoadouts) {
                const bool isRemoved = (msg.flags & kLoadoutFlagRemoved) != 0;
                const bool isDocked = (msg.flags & kLoadoutFlagDocked) != 0;
                if (!isRemoved) {
                    std::lock_guard<std::mutex> lock(g_stateMutex);
                    g_destroyedNetIds.erase(msg.shipNetId);
                    g_lastSentCombatHud.erase(msg.shipNetId);
                    g_lastSentPilotXp.erase(msg.shipNetId);
                }
                std::vector<std::string> mods;
                mods.reserve(msg.moduleCount);
                for (uint8_t i = 0; i < msg.moduleCount && i < kMaxSyncedModulesPerShip; ++i) {
                    if (msg.modules[i][0]) {
                        mods.emplace_back(msg.modules[i]);
                    }
                }
                MpHooks::ApplyRemoteShipLoadout(msg.shipNetId, msg.hullTemplate, msg.pilotId,
                                                isDocked, isRemoved, mods);
            }
        }

        if (!remoteShopDeltas.empty()) {
            std::vector<StationStockDelta> merged;
            for (const auto& msg : remoteShopDeltas) {
                for (uint8_t i = 0; i < msg.entryCount && i < kMaxStationStockDeltas; ++i) {
                    const auto& e = msg.entries[i];
                    if (e.itemName[0] && e.countDelta != 0) {
                        merged.push_back({ e.itemName, e.countDelta, e.isShip != 0 });
                    }
                }
            }
            if (!merged.empty()) {
                MpHooks::ApplyRemoteStationStockDelta(merged);
            }
        }
    }

    // 2. Host broadcasts 20 Hz ship snapshots + authoritative death sweep
    if (syncOn && isHost && isConnected && (now - g_lastSnapshotSendMs >= 50)) {
        g_lastSnapshotSendMs = now;
        std::vector<LiveShipState> states;
        MpHooks::CollectShipStates(states, arenaOnly);

        std::lock_guard<std::mutex> lock(g_stateMutex);
        std::unordered_set<uint32_t> aliveNow;
        aliveNow.reserve(states.size());
        for (const auto& s : states) {
            if (!s.bDead && s.curHP > 0.0f) {
                aliveNow.insert(s.entityId);
                g_hostSeenAliveIds.insert(s.entityId);
            } else {
                QueueHostShipDestroyedLocked(s.entityId);
            }
        }
        std::vector<uint32_t> missingIds;
        for (const uint32_t prevId : g_hostSeenAliveIds) {
            if (aliveNow.find(prevId) == aliveNow.end()) {
                missingIds.push_back(prevId);
            }
        }
        for (const uint32_t missingId : missingIds) {
            QueueHostShipDestroyedLocked(missingId);
        }

        g_syncedShipCount = static_cast<uint32_t>(states.size());
        if (g_transport && g_transport->IsConnected() && !states.empty()) {
            const uint32_t seq = ++g_snapshotSeq;
            constexpr size_t kChunkMax = 30;
            std::vector<uint8_t> pkt;
            for (size_t offset = 0; offset < states.size(); offset += kChunkMax) {
                const size_t cnt = (std::min)(kChunkMax, states.size() - offset);
                pkt.resize(sizeof(MsgShipSnapshotHeader) + cnt * sizeof(ShipStateEntry));
                MsgShipSnapshotHeader hdr{};
                hdr.hdr = { MsgType::ShipSnapshot, 0, kProtocolVersion };
                hdr.tickSeq = seq;
                hdr.count = static_cast<uint16_t>(cnt);
                std::memcpy(pkt.data(), &hdr, sizeof(hdr));
                auto* dst = reinterpret_cast<ShipStateEntry*>(pkt.data() + sizeof(MsgShipSnapshotHeader));
                for (size_t i = 0; i < cnt; ++i) {
                    const auto& s = states[offset + i];
                    dst[i].entityId = s.entityId;
                    dst[i].pos[0] = s.pos[0]; dst[i].pos[1] = s.pos[1]; dst[i].pos[2] = s.pos[2];
                    dst[i].quat[0] = s.quat[0]; dst[i].quat[1] = s.quat[1]; dst[i].quat[2] = s.quat[2]; dst[i].quat[3] = s.quat[3];
                    dst[i].curHP = s.curHP;
                    dst[i].curShield = s.curShield;
                    dst[i].flags = (s.bDead ? 1u : 0u) | (s.hasShield ? 2u : 0u) | (s.bDocked ? 4u : 0u);
                }
                g_transport->Broadcast(EnetTransport::kChanUnreliable, pkt.data(), pkt.size(), false);
            }
        }
    }

    // 3. Client applies authoritative kills, then smoothly interpolates puppets from Host snapshots
    if (!isHost && !pendingKills.empty()) {
        std::unordered_map<uint32_t, void*> entityMap;
        MpHooks::BuildEntityMap(entityMap, arenaOnly);
        for (const uint32_t killId : pendingKills) {
            auto it = entityMap.find(killId);
            if (it != entityMap.end() && MpHooks::KillShipNative(it->second)) {
                MP_LOG_INFO("[KILL] Ship #%u destroyed (Host authoritative)", killId);
            }
        }
    }

    if (syncOn && !isHost && isConnected) {
        if (!clientShots.empty() || !clientMissiles.empty()) {
            std::unordered_map<uint32_t, void*> entityMap;
            MpHooks::BuildEntityMap(entityMap, arenaOnly);

            for (const auto& shot : clientShots) {
                void* shooterPtr = nullptr;
                if (shot.shooterNetId != 0u) {
                    auto it = entityMap.find(shot.shooterNetId);
                    if (it != entityMap.end()) {
                        shooterPtr = it->second;
                    }
                }
                MpHooks::ReplayWeaponShot(shot, shooterPtr);
            }

            for (const auto& m : clientMissiles) {
                auto ownerIt = entityMap.find(m.ownerNetId);
                if (ownerIt == entityMap.end()) continue;
                void* targetPtr = nullptr;
                if (m.targetNetId != 0u) {
                    auto tgtIt = entityMap.find(m.targetNetId);
                    if (tgtIt != entityMap.end()) {
                        targetPtr = tgtIt->second;
                    }
                }
                MpHooks::ReplayMissileLaunch(m, ownerIt->second, targetPtr);
            }
        }

        const float dt = (g_lastInterpMs == 0)
            ? 0.016f
            : std::clamp(static_cast<float>(now - g_lastInterpMs) * 0.001f, 0.001f, 0.1f);
        g_lastInterpMs = now;
        LerpAndApplyRemoteShips(dt, arenaOnly);
    } else {
        g_lastInterpMs = now;
    }

    // 3b. Periodic Shared Co-op Loot Synchronization (150 ms)
    if (syncOn && isConnected && arenaOnly && !spawnArena && !spawnCustom && (now - g_lastLootScanMs >= 150)) {
        g_lastLootScanMs = now;
        std::vector<LiveLootContainer> liveLoot;
        MpHooks::CollectLiveLootContainers(liveLoot);

        std::unordered_set<void*> livePtrs;
        livePtrs.reserve(liveLoot.size());
        for (const auto& c : liveLoot) {
            livePtrs.insert(c.ptr);
        }

        if (isHost) {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            for (const auto& c : liveLoot) {
                if (g_lootIdByPtr.find(c.ptr) != g_lootIdByPtr.end()) {
                    continue;
                }
                const uint32_t id = g_nextLootId++;
                const char* mName = c.moduleName[0] ? c.moduleName : "Cargo_crate";
                const uint32_t val = (c.nativeCost > 0u)
                    ? (std::max)(500u, c.nativeCost)
                    : LookupSalvageCreditValue(mName);

                TrackedLoot tl{};
                tl.lootId = id;
                tl.ptr = c.ptr;
                tl.creditValue = val;
                tl.moduleName = mName;
                tl.pickupRequested = false;
                tl.spawnTickMs = now;
                g_lootById[id] = tl;
                g_lootIdByPtr[c.ptr] = id;

                if (g_transport && g_transport->IsConnected()) {
                    MsgLootSpawn msg{};
                    msg.hdr = { MsgType::LootSpawn, 0, kProtocolVersion };
                    msg.lootId = id;
                    msg.creditValue = val;
                    msg.pos[0] = c.pos[0];
                    msg.pos[1] = c.pos[1];
                    msg.pos[2] = c.pos[2];
                    CopyStr(msg.moduleName, sizeof(msg.moduleName), mName);
                    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
                }
            }

            std::vector<uint32_t> vanishedIds;
            for (const auto& [id, loot] : g_lootById) {
                if ((now - loot.spawnTickMs >= 300u) && livePtrs.count(loot.ptr) == 0) {
                    vanishedIds.push_back(id);
                }
            }

            for (const uint32_t id : vanishedIds) {
                auto it = g_lootById.find(id);
                if (it == g_lootById.end()) continue;
                const TrackedLoot loot = it->second;
                g_lootIdByPtr.erase(loot.ptr);
                g_lootById.erase(it);
                if (!g_collectedLootIds.insert(id).second) {
                    continue;
                }

                g_headlessCreditsEarned += static_cast<int32_t>(loot.creditValue);
                g_budgetCredits = (std::min)(kMaxBudgetCredits, g_budgetCredits + loot.creditValue);
                g_pendingGameCreditDelta += static_cast<int32_t>(loot.creditValue);
                ++g_hangarRevision;
                PersistHeadlessResultLocked();

                if (g_transport && g_transport->IsConnected()) {
                    MsgLootCollected col{};
                    col.hdr = { MsgType::LootCollected, 0, kProtocolVersion };
                    col.lootId = loot.lootId;
                    col.collectorNetId = 1001u;
                    col.creditValue = loot.creditValue;
                    CopyStr(col.moduleName, sizeof(col.moduleName), loot.moduleName);
                    g_transport->Broadcast(EnetTransport::kChanReliable, &col, sizeof(col), true);
                    BroadcastHangarBudgetLocked();
                }
                MP_LOG_INFO("[LOOT] Host Base #1001 salvaged %s (+%u Cr shared for BOTH players!)",
                            loot.moduleName.c_str(), loot.creditValue);
            }
        } else {
            std::vector<void*> unsyncedToDelete;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                for (const auto& c : liveLoot) {
                    if (g_lootIdByPtr.find(c.ptr) == g_lootIdByPtr.end()) {
                        unsyncedToDelete.push_back(c.ptr);
                    }
                }

                for (auto& [id, loot] : g_lootById) {
                    if (!loot.pickupRequested && (now - loot.spawnTickMs >= 300u) && livePtrs.count(loot.ptr) == 0) {
                        loot.pickupRequested = true;
                        if (g_transport && g_transport->IsConnected()) {
                            MsgLootPickupReq req{};
                            req.hdr = { MsgType::LootPickupReq, 0, kProtocolVersion };
                            req.lootId = id;
                            req.collectorNetId = 2001u;
                            g_transport->Broadcast(EnetTransport::kChanReliable, &req, sizeof(req), true);
                        }
                    }
                }
            }

            for (void* ptr : unsyncedToDelete) {
                MpHooks::RemoveLootContainer(ptr);
            }
        }
    }

    // 4. Periodic carcass counter & 1v1 / Co-op scoreboard
    if (now - g_lastEntityScanMs >= 250) {
        g_lastEntityScanMs = now;
        const uint32_t count = MpHooks::CountLiveCarcasses();
        std::vector<LiveShipState> arenaStates;
        if (arenaOnly) {
            MpHooks::CollectShipStates(arenaStates, true);
        }
        std::optional<CoopScenarioEvent> pendingScenarioEvt;
        uint32_t scenarioWaveNum = 0;
        uint8_t scenarioLostMask = 0;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            uint32_t p1 = 0;
            uint32_t p2 = 0;
            uint32_t pirates = 0;
            bool base1Alive = false;
            bool base2Alive = false;
            if (arenaOnly) {
                for (const auto& s : arenaStates) {
                    if (s.bDead || s.curHP <= 0.0f || g_destroyedNetIds.count(s.entityId) > 0) {
                        continue;
                    }
                    if (IsFleet1NetId(s.entityId)) {
                        ++p1;
                        if (s.entityId == 1001u) base1Alive = true;
                    } else if (IsFleet2NetId(s.entityId)) {
                        ++p2;
                        if (s.entityId == 2001u) base2Alive = true;
                    } else if (IsPirateWaveNetId(s.entityId)) {
                        ++pirates;
                    }
                }
            }
            g_liveCarcasses = count;
            if (arenaOnly) {
                g_p1Alive = p1;
                g_p2Alive = p2;
                g_basesAlive = (base1Alive ? 1u : 0u) + (base2Alive ? 1u : 0u);
                g_piratesAlive = pirates;

                if (IsCampaignPreset(g_arenaPreset)) {
                } else if (IsCoopPreset(g_arenaPreset)) {
                    if (base1Alive && base2Alive) {
                        g_arenaHadBothFleets = true;
                    }
                    if (pirates > 0u) {
                        g_coopWaveHadPirates = true;
                    }
                    if (g_arenaHadBothFleets && !g_arenaVictoryLogged && (!base1Alive || !base2Alive)) {
                        g_arenaVictoryLogged = true;
                        g_coopNextWaveAtMs = 0;
                        g_headlessOutcome = 2u;
                        PersistHeadlessResultLocked();
                        const uint8_t lostMask = (!base1Alive ? 1u : 0u) | (!base2Alive ? 2u : 0u);
                        g_matchEndLostBaseMask = lostMask;
                        g_matchEndIsDraw = false;
                        g_matchEndDialogFired = false;
                        g_matchEndDialogAtMs = now + 4500u;
                        g_headlessMatchEndedFlag.store(true, std::memory_order_release);
                        pendingScenarioEvt = CoopScenarioEvent::Defeat;
                        scenarioWaveNum = g_coopWave;
                        scenarioLostMask = lostMask;
                        const char* lostWho = (!base1Alive && !base2Alive)
                            ? "Both Motherships"
                            : (!base1Alive ? "Player1 Mothership" : "Player2 Mothership");
                        char banner[192] = {};
                        std::snprintf(banner, sizeof(banner),
                                      "DEFEAT! %s destroyed on Wave %u/%u! - Ending mission...",
                                      lostWho, g_coopWave, kCoopMaxWaves);
                        g_matchBanner = banner;
                        MP_LOG_INFO("[CO-OP] DEFEAT! %s destroyed on Wave %u/%u.", lostWho, g_coopWave, kCoopMaxWaves);
                    } else if (g_arenaHadBothFleets && !g_arenaVictoryLogged &&
                               g_coopWave > 0u && g_coopWaveHadPirates && pirates == 0u) {
                        if (g_coopWave < kCoopMaxWaves) {
                            g_coopWaveHadPirates = false;
                            g_headlessWavesCleared = static_cast<uint8_t>(g_coopWave);
                            g_headlessCreditsEarned += 25000;
                            PersistHeadlessResultLocked();
                            pendingScenarioEvt = CoopScenarioEvent::WaveCleared;
                            scenarioWaveNum = g_coopWave;
                            if (isHost && g_coopNextWaveAtMs == 0) {
                                g_coopNextWaveAtMs = now + 10000;
                                g_budgetCredits = (std::min)(kMaxBudgetCredits, g_budgetCredits + 25000u);
                                ++g_hangarRevision;
                                g_pendingActions.push_back({ PendingOp::SendHangarBudget });
                                char banner[192] = {};
                                std::snprintf(banner, sizeof(banner),
                                              "Wave %u/%u CLEARED! (+25,000 Cr Budget) Next wave in 10s...",
                                              g_coopWave, kCoopMaxWaves);
                                g_matchBanner = banner;
                                MP_LOG_INFO("[CO-OP] Wave %u/%u cleared! +25,000 Cr Shop Budget (Total: %u Cr)",
                                            g_coopWave, kCoopMaxWaves, g_budgetCredits);
                            } else if (!isHost) {
                                char banner[192] = {};
                                std::snprintf(banner, sizeof(banner),
                                              "Wave %u/%u CLEARED! Preparing next wave...",
                                              g_coopWave, kCoopMaxWaves);
                                g_matchBanner = banner;
                            }
                        } else {
                            g_arenaVictoryLogged = true;
                            ++g_p1Wins;
                            g_headlessWavesCleared = static_cast<uint8_t>(kCoopMaxWaves);
                            g_headlessCreditsEarned += 75000;
                            g_headlessOutcome = 1u;
                            PersistHeadlessResultLocked();
                            g_matchEndLostBaseMask = 0;
                            g_matchEndIsDraw = false;
                            g_matchEndDialogFired = false;
                            g_matchEndDialogAtMs = now + 7000u;
                            g_headlessMatchEndedFlag.store(true, std::memory_order_release);
                            pendingScenarioEvt = CoopScenarioEvent::Victory;
                            scenarioWaveNum = kCoopMaxWaves;
                            if (isHost) {
                                g_budgetCredits = (std::min)(kMaxBudgetCredits, g_budgetCredits + 75000u);
                                ++g_hangarRevision;
                                g_pendingActions.push_back({ PendingOp::SendHangarBudget });
                            }
                            char banner[192] = {};
                            std::snprintf(banner, sizeof(banner),
                                          "CO-OP VICTORY! All %u waves defeated! (+75k Cr) Returning to Hangar...",
                                          kCoopMaxWaves);
                            g_matchBanner = banner;
                            MP_LOG_INFO("[CO-OP] VICTORY! All %u Pirate waves eliminated! +75,000 Cr earned!", kCoopMaxWaves);
                        }
                    }
                } else {
                    if (p1 > 0 && p2 > 0) {
                        g_arenaHadBothFleets = true;
                    }
                    if (g_arenaHadBothFleets && !g_arenaVictoryLogged && (p1 == 0 || p2 == 0)) {
                        g_arenaVictoryLogged = true;
                        g_headlessCreditsEarned += 40000;
                        g_headlessOutcome = ((isHost && p1 > 0) || (!isHost && p2 > 0)) ? 1u : 2u;
                        PersistHeadlessResultLocked();
                        g_matchEndLostBaseMask = 0;
                        g_matchEndIsDraw = (p1 == 0 && p2 == 0);
                        g_matchEndDialogFired = false;
                        g_matchEndDialogAtMs = now + 3500u;
                        g_headlessMatchEndedFlag.store(true, std::memory_order_release);
                        char banner[192] = {};
                        if (p1 == 0 && p2 == 0) {
                            std::snprintf(banner, sizeof(banner),
                                          "DRAW in Round #%u! (Series %u : %u) - Ending match...",
                                          g_arenaSeq, g_p1Wins, g_p2Wins);
                            MP_LOG_INFO("[ARENA] DRAW in Round #%u! (Series %u : %u)", g_arenaSeq, g_p1Wins, g_p2Wins);
                        } else if (p1 == 0) {
                            ++g_p2Wins;
                            std::snprintf(banner, sizeof(banner),
                                          "VICTORY: Player2 wins Round #%u! (Series %u : %u) - Ending match...",
                                          g_arenaSeq, g_p1Wins, g_p2Wins);
                            MP_LOG_INFO("[ARENA] VICTORY: Player2 (Fleet 2) wins Round #%u! (Series %u : %u)",
                                        g_arenaSeq, g_p1Wins, g_p2Wins);
                        } else {
                            ++g_p1Wins;
                            std::snprintf(banner, sizeof(banner),
                                          "VICTORY: Player1 wins Round #%u! (Series %u : %u) - Ending match...",
                                          g_arenaSeq, g_p1Wins, g_p2Wins);
                            MP_LOG_INFO("[ARENA] VICTORY: Player1 (Fleet 1) wins Round #%u! (Series %u : %u)",
                                        g_arenaSeq, g_p1Wins, g_p2Wins);
                        }
                        g_matchBanner = banner;
                    }
                }
            }
        }
        if (pendingScenarioEvt.has_value()) {
            MpHooks::TriggerCoopScenarioEvent(*pendingScenarioEvt, scenarioWaveNum, scenarioLostMask);
            if (*pendingScenarioEvt == CoopScenarioEvent::WaveCleared) {
                MpHooks::AddPlayerCreditsNative(25000);
            }
        }
    }

    // 5. Show native end-of-mission ShowMsgBox after dramatic delay
    if (arenaOnly) {
        bool showEndNow = false;
        uint8_t endOutcome = 0;
        uint8_t endLostMask = 0;
        uint32_t endWave = 0;
        int32_t endCredits = 0;
        bool endIsCoop = false;
        bool endIsDraw = false;
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (!IsCampaignPreset(g_arenaPreset) &&
                g_arenaVictoryLogged && !g_matchEndDialogFired &&
                g_matchEndDialogAtMs != 0 && now >= g_matchEndDialogAtMs) {
                g_matchEndDialogFired = true;
                g_matchEndDialogAtMs = 0;
                showEndNow = true;
                endOutcome = g_headlessOutcome;
                endLostMask = g_matchEndLostBaseMask;
                endWave = g_coopWave;
                endCredits = g_headlessCreditsEarned;
                endIsCoop = IsCoopPreset(g_arenaPreset);
                endIsDraw = g_matchEndIsDraw;
            }
        }
        if (showEndNow) {
            MpHooks::ShowMatchEndDialog(endOutcome, endLostMask, endWave, kCoopMaxWaves,
                                        endCredits, endIsCoop, endIsDraw);
        }
    }
}

void MpSession::OnLocalFlightChanged(const std::vector<uint32_t>& memberNetIds) {
    if (memberNetIds.empty()) return;
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_arenaMode || !g_transport || !g_transport->IsConnected()) {
        return;
    }
    // Coalesce rapid updates for the SAME flight leader within one tick,
    // while preserving distinct flights emitted during a split (old flight AutoPickLeader + new flight AddPilot).
    if (!g_pendingActions.empty() &&
        g_pendingActions.back().op == PendingOp::SendFlightSync &&
        g_pendingActions.back().flightMsg.memberCount > 0 &&
        g_pendingActions.back().flightMsg.memberNetIds[0] == memberNetIds[0]) {
        g_pendingActions.pop_back();
    }
    Action act{};
    act.op = PendingOp::SendFlightSync;
    act.flightMsg.hdr = { MsgType::FlightSync, 0, kProtocolVersion };
    const size_t cnt = (std::min)(memberNetIds.size(), kMaxSyncedFlightMembers);
    act.flightMsg.memberCount = static_cast<uint8_t>(cnt);
    for (size_t i = 0; i < cnt; ++i) {
        act.flightMsg.memberNetIds[i] = memberNetIds[i];
    }
    g_pendingActions.push_back(act);
    MP_LOG_INFO("[FLIGHT] Local flight changed (%zu ships, leader=#%u)", cnt, memberNetIds[0]);
}

void MpSession::OnHostRescuePodSpawned(uint32_t podNetId, uint8_t ownerTeam, const float pos[3], const char* pilotId) {
    if (!pos || !pilotId) return;
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) return;
    Action act{};
    act.op = PendingOp::SendRescuePodSpawn;
    act.podSpawnMsg.hdr = { MsgType::RescuePodSpawn, 0, kProtocolVersion };
    act.podSpawnMsg.podNetId = podNetId;
    act.podSpawnMsg.ownerTeam = ownerTeam;
    act.podSpawnMsg.pos[0] = pos[0];
    act.podSpawnMsg.pos[1] = pos[1];
    act.podSpawnMsg.pos[2] = pos[2];
    CopyStr(act.podSpawnMsg.pilotId, sizeof(act.podSpawnMsg.pilotId), pilotId);
    g_pendingActions.push_back(act);
}

void MpSession::OnClientRescuePodPickupReq(uint32_t podNetId, uint32_t collectorNetId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || g_transport->IsHost() || !g_transport->IsConnected()) return;
    Action act{};
    act.op = PendingOp::SendRescuePodPickupReq;
    act.podPickupReqMsg.hdr = { MsgType::RescuePodPickupReq, 0, kProtocolVersion };
    act.podPickupReqMsg.podNetId = podNetId;
    act.podPickupReqMsg.collectorNetId = collectorNetId;
    g_pendingActions.push_back(act);
}

void MpSession::OnHostRescuePodPickedUp(uint32_t podNetId, uint32_t collectorNetId, const char* pilotId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) return;
    Action act{};
    act.op = PendingOp::SendRescuePodPickedUp;
    act.podPickedUpMsg.hdr = { MsgType::RescuePodPickedUp, 0, kProtocolVersion };
    act.podPickedUpMsg.podNetId = podNetId;
    act.podPickedUpMsg.collectorNetId = collectorNetId;
    CopyStr(act.podPickedUpMsg.pilotId, sizeof(act.podPickedUpMsg.pilotId), pilotId ? pilotId : "");
    g_pendingActions.push_back(act);
}

void MpSession::OnHostRescuePodDestroyed(uint32_t podNetId, const char* pilotId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_syncEnabled || !g_transport || !g_transport->IsHost() || !g_transport->IsConnected()) return;
    Action act{};
    act.op = PendingOp::SendRescuePodDestroyed;
    act.podDestroyedMsg.hdr = { MsgType::RescuePodDestroyed, 0, kProtocolVersion };
    act.podDestroyedMsg.podNetId = podNetId;
    CopyStr(act.podDestroyedMsg.pilotId, sizeof(act.podDestroyedMsg.pilotId), pilotId ? pilotId : "");
    g_pendingActions.push_back(act);
}

void MpSession::SendCampaignSaveHeader(const MsgCampaignSaveHeader& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    g_campaignSyncStatus = CampaignSyncStatus::NotSynced;
    ++g_hangarRevision;
    Action act{};
    act.op = PendingOp::SendCampaignSaveHeader;
    act.campaignSaveHeaderMsg = msg;
    act.campaignSaveHeaderMsg.hdr = { MsgType::CampaignSaveHeader, 0, kProtocolVersion };
    g_pendingActions.push_back(act);
}

void MpSession::SendCampaignSaveSyncAck(CampaignSyncStatus status, uint32_t clientRevision, uint64_t clientHash) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || g_transport->IsHost()) return;
    Action act{};
    act.op = PendingOp::SendCampaignSaveSyncAck;
    act.campaignSaveSyncAckMsg.hdr = { MsgType::CampaignSaveSyncAck, 0, kProtocolVersion };
    act.campaignSaveSyncAckMsg.status = status;
    act.campaignSaveSyncAckMsg.clientRevision = clientRevision;
    act.campaignSaveSyncAckMsg.clientHash = clientHash;
    g_pendingActions.push_back(act);
}

void MpSession::SetLocalCampaignSyncStatus(CampaignSyncStatus status) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (g_campaignSyncStatus != status) {
        g_campaignSyncStatus = status;
        ++g_hangarRevision;
    }
}

void MpSession::SendCampaignSaveBlob(uint32_t revision, const std::string& serializedSave) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    const size_t total = serializedSave.size();
    const size_t chunkCountSz = (total + kCampaignSaveChunkMaxBytes - 1) / kCampaignSaveChunkMaxBytes;
    if (total == 0 || chunkCountSz == 0 || chunkCountSz > 512) {
        MP_LOG_ERROR("[CAMPAIGN] Campaign save too large or empty (%zu bytes, %zu chunks) - cannot send",
                     total, chunkCountSz);
        return;
    }
    const uint16_t chunkCount = static_cast<uint16_t>(chunkCountSz);
    for (uint16_t i = 0; i < chunkCount; ++i) {
        const size_t off = static_cast<size_t>(i) * kCampaignSaveChunkMaxBytes;
        const size_t len = (std::min)(kCampaignSaveChunkMaxBytes, total - off);
        Action act{};
        act.op = PendingOp::SendCampaignSaveChunk;
        act.campaignSaveChunkMsg.hdr = { MsgType::CampaignSaveChunk, 0, kProtocolVersion };
        act.campaignSaveChunkMsg.revision = revision;
        act.campaignSaveChunkMsg.chunkIndex = i;
        act.campaignSaveChunkMsg.chunkCount = chunkCount;
        act.campaignSaveChunkMsg.payloadLen = static_cast<uint16_t>(len);
        std::memcpy(act.campaignSaveChunkMsg.data, serializedSave.data() + off, len);
        g_pendingActions.push_back(act);
    }
}

void MpSession::SendCampaignLaunchContract(const char* contractId, const char* levelName, uint32_t revision, uint64_t contentHash) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    Action act{};
    act.op = PendingOp::SendCampaignLaunchContract;
    act.campaignLaunchMsg.hdr = { MsgType::CampaignLaunchContract, 0, kProtocolVersion };
    act.campaignLaunchMsg.revision = revision;
    act.campaignLaunchMsg.contentHash = contentHash;
    CopyStr(act.campaignLaunchMsg.contractId, sizeof(act.campaignLaunchMsg.contractId), contractId ? contractId : "");
    CopyStr(act.campaignLaunchMsg.levelName, sizeof(act.campaignLaunchMsg.levelName), levelName ? levelName : "");
    g_pendingActions.push_back(act);
}

void MpSession::SendCampaignContractResult(bool victory, uint32_t newRevision, int32_t rewardEach, const char* contractId) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    Action act{};
    act.op = PendingOp::SendCampaignContractResult;
    act.campaignResultMsg.hdr = { MsgType::CampaignContractResult, 0, kProtocolVersion };
    act.campaignResultMsg.victory = victory ? 1u : 0u;
    act.campaignResultMsg.newRevision = newRevision;
    act.campaignResultMsg.rewardEach = rewardEach;
    CopyStr(act.campaignResultMsg.contractId, sizeof(act.campaignResultMsg.contractId), contractId ? contractId : "");
    g_pendingActions.push_back(act);
}

void MpSession::SendCampaignSpawnWave(const char* contractId, uint32_t waveIndex) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost() || !contractId || !contractId[0] || waveIndex == 0u) return;
    Action act{};
    act.op = PendingOp::SendCampaignSpawnWave;
    act.campaignWaveMsg.hdr = { MsgType::CampaignSpawnWave, 0, kProtocolVersion };
    act.campaignWaveMsg.waveIndex = waveIndex;
    CopyStr(act.campaignWaveMsg.contractId, sizeof(act.campaignWaveMsg.contractId), contractId);
    g_pendingActions.push_back(act);
}

void MpSession::SendCampaignClientCredits(int32_t credits) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_transport || !g_transport->IsConnected() || g_transport->IsHost() || credits < 0) return;
    Action act{};
    act.op = PendingOp::SendCampaignClientCredits;
    act.campaignClientCreditsMsg.hdr = { MsgType::CampaignClientCredits, 0, kProtocolVersion };
    act.campaignClientCreditsMsg.credits = credits;
    g_pendingActions.push_back(act);
}

void MpSession::ResetEntityTrackingForNewLevel() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_destroyedNetIds.clear();
    g_hostSeenAliveIds.clear();
    g_remoteTargets.clear();
    g_lastSnapshotRecvSeq = 0;
    g_hasLastSnapshotRecvSeq = false;
    g_pendingClientKills.clear();
    g_pendingRemoteRoundPatrols.clear();
    g_pendingRemoteStances.clear();
    g_pendingRemoteCombatHud.clear();
    g_lastSentCombatHud.clear();
    g_lastCombatHudSyncMs.store(0, std::memory_order_release);
    g_pendingRemotePilotXp.clear();
    g_pendingRemotePilotPerks.clear();
    g_lastSentPilotXp.clear();
    g_seenPilotPerks.clear();
    g_lastPilotProgressSyncMs = 0;
    g_pauseController.Reset(kPauseMode1x);
    g_hasPendingGamePause = false;
    g_pendingGamePauseActor.clear();
}

void MpSession::LeaveMatch() {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (!g_arenaMode) return;
    const bool alreadyEnded = g_arenaVictoryLogged;
    EndMatchLocked(alreadyEnded);
    if (!alreadyEnded) {
        g_pendingActions.push_back({ PendingOp::SendMatchLeft });
        MP_LOG_INFO("[MATCH] You left the match");
    }
}

bool MpSession::ConsumeMatchAborted() {
    return g_matchAborted.exchange(false, std::memory_order_acq_rel);
}

SessionSnapshot MpSession::GetSnapshot() {
    SessionSnapshot snap;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        snap.isActive        = g_transport && g_transport->IsActive();
        snap.isHost          = g_transport && g_transport->IsHost();
        snap.isConnected     = g_transport && g_transport->IsConnected();
        snap.syncEnabled     = g_syncEnabled;
        snap.arenaMode       = g_arenaMode;
        snap.coopMode        = g_arenaMode && IsCoopPreset(g_arenaPreset);
        snap.arenaSeq        = g_arenaSeq;
        snap.arenaPreset     = g_arenaPreset;
        snap.coopWave        = g_coopWave;
        snap.coopMaxWaves    = kCoopMaxWaves;
        snap.peerCount       = g_transport ? g_transport->GetPeerCount() : 0;
        snap.rttMs           = g_transport ? g_transport->GetRttMs() : 0;
        snap.pauseMode       = g_lastKnownPauseMode;
        snap.liveCarcasses   = g_liveCarcasses;
        snap.syncedShipCount = g_syncedShipCount;
        snap.p1Alive         = g_p1Alive;
        snap.p2Alive         = g_p2Alive;
        snap.basesAlive      = g_basesAlive;
        snap.piratesAlive    = g_piratesAlive;
        snap.p1Wins          = g_p1Wins;
        snap.p2Wins          = g_p2Wins;
        snap.ordersForwarded = g_ordersForwarded;
        snap.shotsSynced     = g_shotsSynced;
        snap.playerName      = g_playerName;
        snap.targetIp        = g_targetIp;
        snap.port            = g_port;
        snap.lastPauseBy     = g_lastPauseBy;
        snap.pauseBanner     = g_pauseController.GetBannerText(GetTickCount64());
        snap.matchBanner     = g_matchBanner;

        snap.budgetCredits      = g_budgetCredits;
        snap.localSpent         = ComputeFleetCost(g_localFleet);
        snap.remoteSpent        = g_hasRemoteFleet ? ComputeFleetCost(g_remoteFleet) : 0u;
        snap.localActivePilots  = CountActivePilots(g_localFleet);
        snap.remoteActivePilots = g_hasRemoteFleet ? CountActivePilots(g_remoteFleet) : 0u;
        snap.localReady         = g_localReady;
        snap.remoteReady        = g_remoteReady;
        snap.hasRemoteFleet     = g_hasRemoteFleet;
        snap.customMode         = g_customMode;
        snap.selectedContractId = g_selectedContractId;
        snap.campaignSyncStatus = g_campaignSyncStatus;
        snap.remotePlayerName   = g_remotePlayerName;
        snap.remoteVersion      = g_remoteVersion;
        snap.protocolMismatch   = g_protocolMismatch;
        snap.partnerLeftMatch   = g_partnerLeftMatch;
        snap.partnerDisconnected = g_partnerDisconnected;
        snap.chat.assign(g_chat.begin(), g_chat.end());
        snap.hangarRevision     = g_hangarRevision;
    }
    snap.recentLogs = Logger::GetRecentLines(&snap.logRevision);
    return snap;
}

} // namespace swmp