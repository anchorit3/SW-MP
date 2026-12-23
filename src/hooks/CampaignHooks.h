#pragma once

#include "../game/CoopCampaignSave.h"
#include "../net/Protocol.h"
#include <cstdint>
#include <string>
#include <vector>

namespace swmp::CampaignHooks {

struct LobbyCampaignSummary {
    bool loaded = false;
    uint32_t revision = 0;
    int32_t p1Credits = 0;
    int32_t p2Credits = 0;
    int32_t p1Debt = 0;
    int32_t p2Debt = 0;
    std::vector<std::string> completedContracts;
};

/// Generates loose contract level files under DATA\Scripts\coop_contract_0{1,2}\
/// and registers the RescuePod permadeath callback.
bool Install();

/// Unregisters callbacks and clears active campaign state.
void Shutdown();

/// Per-frame tick on StarWolves.exe main thread: handles pending contract boot,
/// fleet/enemy spawning, victory detection, hotkeys, and E2E test automation.
void Tick();

/// Returns <sw_mp.dll dir>\coop_campaign.save without hardcoded user paths.
std::wstring GetDefaultCampaignSavePath();

LobbyCampaignSummary GetLobbyCampaignSummary();
void SyncSaveToConnectedClient();
bool IsInContractLevel();
bool IsContractActive();
void OnReturnedToMainMenu();

/// Loads (or creates) a pair campaign save and launches the specified contract level.
bool StartContract(const std::string& contractId, const std::wstring& savePath, bool isHostSide = true);

bool RequestRetreat();

bool LoadOrCreateCampaignSave(const std::wstring& savePath, CoopCampaignSave& outSave);
bool CommitPortCampaignSave(const std::wstring& savePath,
                            CoopCampaignSave& save,
                            uint32_t expectedBaseRevision);

/// Network callbacks invoked by MpSession on the game main thread.
void OnRemoteCampaignSaveHeader(const MsgCampaignSaveHeader& hdr);
void OnRemoteCampaignSaveReceived(uint32_t revision, const std::string& serializedSave);
void OnRemoteContractLaunch(const std::string& contractId, const std::string& levelName, uint32_t revision, uint64_t contentHash);
void OnRemoteCampaignSpawnWave(const std::string& contractId, uint32_t waveIndex);
void OnRemoteContractResult(bool victory, uint32_t newRevision, int32_t rewardEach, const std::string& contractId);
void OnRemoteClientCredits(int32_t credits);
void OnPeerDisconnected();

} // namespace swmp::CampaignHooks
