#pragma once

#include "ContractMail.h"
#include "FleetProfile.h"
#include "IntermissionTrade.h"
#include "MercenaryPool.h"
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

constexpr uint32_t kCoopCampaignSaveSchemaVersion = 3;

/// Decision produced when comparing local and remote copies of a pair's CoopCampaignSave.
enum class CampaignSyncDecision : uint8_t {
    Equal = 0,
    UseLocalNewer = 1,
    UseRemoteNewer = 2,
    ConflictBothChanged = 3,
};

/// Persistent save owned by a specific pair of co-op players (independent from native SW1 saves).
struct CoopCampaignSave {
    uint32_t schemaVersion = kCoopCampaignSaveSchemaVersion;
    uint32_t revision = 1;
    uint32_t lastSyncedRevision = 0;
    std::string campaignId;
    std::string pairKey;
    std::string player1Name;
    std::string player2Name;
    std::string activeContractId;
    std::vector<std::string> completedContracts;
    int32_t sharedCreditsPool = 0;
    int32_t player1Debt = 0;
    int32_t player2Debt = 0;
    FleetProfile player1Fleet;
    FleetProfile player2Fleet;
    MercenaryPoolState mercenaryPool;
    LoanLedger loanLedger;
    MailInboxState mailInbox;
    LootTableState pendingLootTable;
    uint8_t nextLootFirstPick = 1;
};

/// Builds a fresh starter co-op campaign save for two Motherships and starter wings.
CoopCampaignSave CreateStarterCampaignSave(const std::string& campaignId,
                                           const std::string& p1Name,
                                           const std::string& p2Name);

/// Serializes a CoopCampaignSave into a human-readable INI/text document.
std::string SerializeCoopCampaignSave(const CoopCampaignSave& save);

/// Parses a serialized CoopCampaignSave document. Returns false if header/blocks are invalid.
bool DeserializeCoopCampaignSave(const std::string& text, CoopCampaignSave& outSave);

/// Deterministic FNV-1a 64-bit hash over canonical save contents (excludes lastSyncedRevision).
uint64_t ComputeCampaignContentHash(const CoopCampaignSave& save);

/// Resolves whether to keep local save, accept remote save, or prompt user on divergence.
CampaignSyncDecision ResolveCampaignSaveSync(uint32_t localRev,
                                             uint32_t localLastSynced,
                                             uint64_t localHash,
                                             uint32_t remoteRev,
                                             uint32_t remoteLastSynced,
                                             uint64_t remoteHash);

enum class CampaignSaveLoadResult : uint8_t {
    Ok = 0,
    NotFound = 1,
    IoError = 2,
    ParseError = 3,
};

/// Atomically writes a serialized CoopCampaignSave to disk (<path>.tmp -> MoveFileExW).
bool SaveCoopCampaignToFile(const std::wstring& path, const CoopCampaignSave& save);

bool SaveCoopCampaignIfRevisionMatches(const std::wstring& path,
                                       const CoopCampaignSave& save,
                                       uint32_t expectedDiskRevision);

CampaignSaveLoadResult LoadCoopCampaignFromFileEx(const std::wstring& path, CoopCampaignSave& outSave);

/// Reads and parses a CoopCampaignSave from disk.
bool LoadCoopCampaignFromFile(const std::wstring& path, CoopCampaignSave& outSave);

/// Returns true if contractId is already listed in completedContracts.
bool HasCompletedContract(const CoopCampaignSave& save, const std::string& contractId);

bool AreSameCampaignIdentity(const CoopCampaignSave& a, const CoopCampaignSave& b);
std::string GenerateUniqueCampaignId(const std::string& p1Name, const std::string& p2Name);

struct DriftingPodRecord {
    uint8_t ownerTeam = 1;
    std::string pilotId;
};

struct ContractDefeatInput {
    std::string contractId;
    bool player1BaseDestroyed = false;
    bool player2BaseDestroyed = false;
    bool isRetreat = false;
    std::vector<DriftingPodRecord> driftingPods;
};

struct ContractDefeatSummary {
    int32_t player1RebuildCost = 0;
    int32_t player2RebuildCost = 0;
    int32_t player1PaidCredits = 0;
    int32_t player2PaidCredits = 0;
    int32_t player1AddedDebt = 0;
    int32_t player2AddedDebt = 0;
    int32_t lostPilotsCount = 0;
    LoanResolutionSummary loanResolution;
};

int32_t ComputeMothershipRebuildCost(const FleetProfile& fleet);

void ApplyContractVictory(CoopCampaignSave& save,
                          const std::string& contractId,
                          int32_t rewardCreditsTotal,
                          const FleetProfile* exportedP1,
                          const FleetProfile* exportedP2,
                          bool isDebtRepayment = false,
                          LoanResolutionSummary* outLoanResolution = nullptr,
                          bool collectSalvageToLootTable = false);

ContractDefeatSummary ApplyContractDefeat(CoopCampaignSave& save,
                                          const ContractDefeatInput& input,
                                          const FleetProfile* exportedP1,
                                          const FleetProfile* exportedP2);

/// Records immediate pilot permadeath in the pair save on disk (leaving hulls and modules
/// intact from the port save per docs/COOP_DESIGN.md), bumps revision, and saves atomically.
bool RecordCampaignPilotPermadeath(const std::wstring& path,
                                   uint8_t ownerTeam,
                                   const std::string& pilotId);

bool HireCampaignMercenary(CoopCampaignSave& save,
                           const std::string& mercId,
                           uint8_t playerIndex,
                           const std::string& assignedShipHull = "");

const MercenaryEntry* HireCampaignRecruit(CoopCampaignSave& save,
                                          uint8_t playerIndex,
                                          const std::string& assignedShipHull = "");

bool ReleaseCampaignMercenary(CoopCampaignSave& save,
                              const std::string& mercId,
                              uint8_t playerIndex);

bool AssignCampaignPilotHull(CoopCampaignSave& save,
                             uint8_t playerIndex,
                             const std::string& pilotId,
                             const std::string& newShipHull);

bool TransferCampaignItem(CoopCampaignSave& save,
                          uint8_t fromPlayer,
                          uint8_t toPlayer,
                          const std::string& itemName,
                          bool isShip,
                          int32_t count,
                          bool fromPortStorage = true);

uint32_t LoanCampaignItem(CoopCampaignSave& save,
                          uint8_t ownerPlayer,
                          uint8_t borrowerPlayer,
                          const std::string& itemName,
                          bool isShip,
                          int32_t count);

bool ContributeCampaignSharedFund(CoopCampaignSave& save,
                                  uint8_t playerIndex,
                                  int32_t amount);

bool WithdrawCampaignSharedFund(CoopCampaignSave& save,
                                uint8_t playerIndex,
                                int32_t amount);

BlackMarketCoopStatus EvaluateCampaignBlackMarket(const CoopCampaignSave& save);

std::vector<ContractMailEntry> GetCampaignAvailableMails(const CoopCampaignSave& save);

bool MarkCampaignMailRead(CoopCampaignSave& save, const std::string& contractId);
bool MarkCampaignMailAccepted(CoopCampaignSave& save, const std::string& contractId);
bool MarkCampaignMailDeclined(CoopCampaignSave& save, const std::string& contractId);

bool HasPendingCampaignLoot(const CoopCampaignSave& save);
bool ClaimCampaignLootItem(CoopCampaignSave& save, uint32_t entryId, uint8_t playerIndex);
bool PassCampaignLootTurn(CoopCampaignSave& save, uint8_t playerIndex);
uint32_t AutoDistributeCampaignLoot(CoopCampaignSave& save);

} // namespace swmp
