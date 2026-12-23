#pragma once

#include "FleetProfile.h"

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

constexpr uint32_t kLoanLedgerSchemaVersion = 1;
constexpr uint32_t kLootTableSchemaVersion = 1;

/// One salvageable item entry placed onto the post-mission shared loot table.
struct LootEntry {
    uint32_t entryId = 0;
    FleetInventoryItem item;
    uint8_t collectedByPlayer = 0;
    bool claimed = false;
    uint8_t claimedByPlayer = 0;
};

/// State of the post-mission alternating loot draft between P1 and P2.
struct LootTableState {
    uint8_t currentTurnPlayer = 1;
    uint32_t nextEntryId = 1;
    std::vector<LootEntry> entries;
};

/// One-mission item loan record tracking ownership and settlement state.
struct LoanRecord {
    uint32_t loanId = 0;
    std::string itemName;
    bool isShip = false;
    int32_t count = 1;
    uint8_t ownerPlayer = 0;
    uint8_t borrowerPlayer = 0;
    bool active = true;
};

/// Persistent ledger of active and historical intermission item loans.
struct LoanLedger {
    uint32_t nextLoanId = 1;
    std::vector<LoanRecord> records;
};

struct ReturnedLoanItem {
    uint8_t borrowerPlayer = 0;
    uint8_t ownerPlayer = 0;
    std::string itemName;
    bool isShip = false;
    int32_t recoveredFromPortStorage = 0;
    int32_t recoveredFromMissionState = 0;
};

/// Aggregated result of settling active loans after a mission ends.
struct LoanResolutionSummary {
    uint32_t returnedCount = 0;
    uint32_t lostCount = 0;
    int32_t totalLostReplacementValue = 0;
    std::vector<uint32_t> returnedLoanIds;
    std::vector<uint32_t> lostLoanIds;
    std::vector<ReturnedLoanItem> returnedItems;
};

/// Initializes the shared loot table for a new intermission draft.
void InitLootTable(LootTableState& state,
                   const std::vector<LootEntry>& salvageEntries,
                   uint8_t firstPickPlayer = 1);

/// Claims an unclaimed loot entry for the active turn player into their portStorage and advances the turn.
bool ClaimLootItem(LootTableState& state,
                   uint32_t entryId,
                   uint8_t playerIndex,
                   FleetProfile& targetFleet);

/// Passes the active player's loot draft turn to the partner.
bool PassLootTurn(LootTableState& state, uint8_t playerIndex);

/// Alternately distributes all remaining unclaimed loot entries into players' portStorage starting from currentTurnPlayer.
uint32_t AutoDistributeRemaining(LootTableState& state,
                                 FleetProfile& p1Fleet,
                                 FleetProfile& p2Fleet);

/// Transfers an item stack directly between two fleets (portStorage-to-portStorage or cargo-to-cargo).
bool TransferItemBetweenPlayers(FleetProfile& fromFleet,
                                FleetProfile& toFleet,
                                const std::string& itemName,
                                bool isShip,
                                int32_t count,
                                bool fromPortStorage = true);

/// Loans items from owner's portStorage to borrower's portStorage for the next mission. Returns assigned loanId or 0 on failure.
uint32_t LoanItemForNextMission(LoanLedger& ledger,
                                uint8_t ownerPlayer,
                                FleetProfile& ownerFleet,
                                uint8_t borrowerPlayer,
                                FleetProfile& borrowerFleet,
                                const std::string& itemName,
                                bool isShip,
                                int32_t count);

/// Settles all active loans after a mission, recovering surviving items into owner's portStorage and valuing losses.
LoanResolutionSummary ResolveLoansAfterMission(LoanLedger& ledger,
                                               FleetProfile& p1Fleet,
                                               FleetProfile& p2Fleet,
                                               bool p1MothershipDestroyed,
                                               bool p2MothershipDestroyed);

/// Moves credits from a fleet into the shared intermission fund with overflow checks.
bool ContributeToSharedFund(FleetProfile& fleet, int32_t& inOutSharedCredits, int32_t amount);

/// Moves credits from the shared intermission fund into a fleet with overflow checks.
bool WithdrawFromSharedFund(FleetProfile& fleet, int32_t& inOutSharedCredits, int32_t amount);

/// Serializes a LoanLedger into a versioned INI document.
std::string SerializeLoanLedger(const LoanLedger& ledger);

/// Strictly parses a serialized LoanLedger INI document. Leaves outLedger unchanged on failure.
bool DeserializeLoanLedger(const std::string& text, LoanLedger& outLedger);

std::string SerializeLootTable(const LootTableState& state);

bool DeserializeLootTable(const std::string& text, LootTableState& outState);

std::vector<LootEntry> ExtractMissionSalvageDelta(
    const std::vector<FleetInventoryItem>& preP1Cargo,
    std::vector<FleetInventoryItem>& inOutPostP1Cargo,
    const std::vector<FleetInventoryItem>& preP2Cargo,
    std::vector<FleetInventoryItem>& inOutPostP2Cargo);

std::vector<LootEntry> ExtractMissionSalvageDelta(
    const FleetProfile& preP1Fleet,
    FleetProfile& inOutPostP1Fleet,
    const FleetProfile& preP2Fleet,
    FleetProfile& inOutPostP2Fleet,
    const LoanResolutionSummary* resolvedLoans = nullptr);

} // namespace swmp
