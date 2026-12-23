#include "IntermissionTrade.h"

#include "HangarCatalog.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <locale>
#include <set>
#include <sstream>

namespace swmp {

namespace {

bool IsValidPlayer(uint8_t playerIndex) {
    return playerIndex == 1 || playerIndex == 2;
}

uint8_t OtherPlayer(uint8_t playerIndex) {
    return (playerIndex == 1) ? 2 : 1;
}

int32_t MaxAddableToStorage(const std::vector<FleetInventoryItem>& storage,
                            const std::string& itemName,
                            bool isShip) {
    constexpr int32_t kMaxInt = std::numeric_limits<int32_t>::max();
    for (const auto& entry : storage) {
        if (entry.name == itemName && entry.isShip == isShip) {
            if (entry.count < 0) return 0;
            return kMaxInt - entry.count;
        }
    }
    return kMaxInt;
}

bool CanMergeIntoStorage(const std::vector<FleetInventoryItem>& storage,
                         const std::string& itemName,
                         bool isShip,
                         int32_t count) {
    if (itemName.empty() || count <= 0) return false;
    return count <= MaxAddableToStorage(storage, itemName, isShip);
}

bool MergeIntoStorage(std::vector<FleetInventoryItem>& storage,
                      const std::string& itemName,
                      bool isShip,
                      int32_t count) {
    if (!CanMergeIntoStorage(storage, itemName, isShip, count)) return false;
    for (auto& entry : storage) {
        if (entry.name == itemName && entry.isShip == isShip) {
            entry.count += count;
            return true;
        }
    }
    FleetInventoryItem added{};
    added.name = itemName;
    added.count = count;
    added.isShip = isShip;
    storage.push_back(std::move(added));
    return true;
}

int64_t CountAvailableInStorage(const std::vector<FleetInventoryItem>& storage,
                                const std::string& itemName,
                                bool isShip) {
    int64_t total = 0;
    for (const auto& entry : storage) {
        if (entry.name == itemName && entry.isShip == isShip && entry.count > 0) {
            total += static_cast<int64_t>(entry.count);
        }
    }
    return total;
}

int32_t TakeFromStorage(std::vector<FleetInventoryItem>& storage,
                        const std::string& itemName,
                        bool isShip,
                        int32_t maxTake) {
    if (itemName.empty() || maxTake <= 0) return 0;
    int32_t taken = 0;
    for (auto& entry : storage) {
        if (taken >= maxTake) break;
        if (entry.name == itemName && entry.isShip == isShip && entry.count > 0) {
            const int32_t takeNow = std::min(entry.count, maxTake - taken);
            entry.count -= takeNow;
            taken += takeNow;
        }
    }
    storage.erase(
        std::remove_if(storage.begin(), storage.end(),
                       [](const FleetInventoryItem& entry) { return entry.count <= 0; }),
        storage.end());
    return taken;
}

int32_t TakeFromModuleList(std::vector<std::string>& modules,
                           const std::string& itemName,
                           int32_t maxTake) {
    if (itemName.empty() || maxTake <= 0) return 0;
    int32_t taken = 0;
    auto it = modules.begin();
    while (it != modules.end() && taken < maxTake) {
        if (*it == itemName) {
            it = modules.erase(it);
            ++taken;
        } else {
            ++it;
        }
    }
    return taken;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

int32_t TakeFromSurvivingFighterModules(FleetProfile& fleet,
                                        const std::string& itemName,
                                        int32_t maxTake) {
    if (itemName.empty() || maxTake <= 0) return 0;
    int32_t taken = 0;
    for (auto& pilot : fleet.pilots) {
        if (taken >= maxTake) break;
        if (pilot.dead || pilot.isMothershipPilot) continue;
        taken += TakeFromModuleList(pilot.mountedModules, itemName, maxTake - taken);
    }
    return taken;
}

bool TakeAnySpareShip(std::vector<FleetInventoryItem>& storage, std::string& outHullName) {
    for (auto& entry : storage) {
        if (entry.isShip && entry.count > 0 && !entry.name.empty()) {
            outHullName = entry.name;
            --entry.count;
            storage.erase(
                std::remove_if(storage.begin(), storage.end(),
                               [](const FleetInventoryItem& e) { return e.count <= 0; }),
                storage.end());
            return true;
        }
    }
    return false;
}

int32_t TakeBorrowedShipsFromPilots(FleetProfile& fleet,
                                    const std::string& hullName,
                                    int32_t maxTake,
                                    bool allowCargoSpare) {
    if (hullName.empty() || maxTake <= 0) return 0;
    int32_t taken = 0;
    for (auto& pilot : fleet.pilots) {
        if (taken >= maxTake) break;
        if (pilot.dead || pilot.isMothershipPilot) continue;
        if (!EqualsIgnoreCase(pilot.shipHull, hullName)) continue;

        std::string spareHull;
        if (TakeAnySpareShip(fleet.portStorage, spareHull) ||
            (allowCargoSpare && TakeAnySpareShip(fleet.mothershipCargo, spareHull))) {
            pilot.shipHull = std::move(spareHull);
        } else {
            pilot.shipHull.clear();
            pilot.docked = true;
        }
        ++taken;
    }
    return taken;
}

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string SanitizeToken(std::string s) {
    for (char& ch : s) {
        if (ch == '\r' || ch == '\n' || ch == '|' || ch == ',') {
            ch = '_';
        }
    }
    return Trim(s);
}

bool ParseStrictUint32(const std::string& s, uint32_t& outVal) {
    const std::string t = Trim(s);
    if (t.empty() || t[0] == '-' || t[0] == '+') return false;
    for (char ch : t) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) return false;
    }
    errno = 0;
    char* endPtr = nullptr;
    const unsigned long long v = std::strtoull(t.c_str(), &endPtr, 10);
    if (errno == ERANGE || endPtr != t.c_str() + t.size()) return false;
    if (v > std::numeric_limits<uint32_t>::max()) return false;
    outVal = static_cast<uint32_t>(v);
    return true;
}

bool ParseStrictInt32(const std::string& s, int32_t& outVal) {
    const std::string t = Trim(s);
    if (t.empty()) return false;
    size_t start = 0;
    if (t[0] == '-' || t[0] == '+') start = 1;
    if (start >= t.size()) return false;
    for (size_t i = start; i < t.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(t[i]))) return false;
    }
    errno = 0;
    char* endPtr = nullptr;
    const long long v = std::strtoll(t.c_str(), &endPtr, 10);
    if (errno == ERANGE || endPtr != t.c_str() + t.size()) return false;
    if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max()) {
        return false;
    }
    outVal = static_cast<int32_t>(v);
    return true;
}

bool ParseStrictBool(const std::string& s, bool& outVal) {
    std::string low = Trim(s);
    for (char& ch : low) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (low == "1" || low == "true" || low == "yes") {
        outVal = true;
        return true;
    }
    if (low == "0" || low == "false" || low == "no") {
        outVal = false;
        return true;
    }
    return false;
}

bool ParseLoanSectionIndex(const std::string& section) {
    static constexpr const char kPrefix[] = "Loan.";
    constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;
    if (section.size() <= kPrefixLen || section.compare(0, kPrefixLen, kPrefix) != 0) {
        return false;
    }
    uint32_t idx = 0;
    return ParseStrictUint32(section.substr(kPrefixLen), idx);
}

struct PendingLoanParse {
    LoanRecord record{};
    bool hasId = false;
    bool hasItem = false;
    bool hasKind = false;
    bool hasCount = false;
    bool hasOwner = false;
    bool hasBorrower = false;
    bool hasActive = false;
};

bool FinalizePendingLoan(const PendingLoanParse& pending,
                         std::set<uint32_t>& seenIds,
                         uint32_t& maxLoanId,
                         LoanLedger& target) {
    if (!pending.hasId || !pending.hasItem || !pending.hasKind || !pending.hasCount ||
        !pending.hasOwner || !pending.hasBorrower || !pending.hasActive) {
        return false;
    }
    const LoanRecord& r = pending.record;
    if (r.loanId == 0 || r.itemName.empty() || r.count <= 0) return false;
    if (!IsValidPlayer(r.ownerPlayer) || !IsValidPlayer(r.borrowerPlayer)) return false;
    if (r.ownerPlayer == r.borrowerPlayer) return false;
    if (!seenIds.insert(r.loanId).second) return false;
    if (r.loanId > maxLoanId) maxLoanId = r.loanId;
    target.records.push_back(r);
    return true;
}

} // namespace

void InitLootTable(LootTableState& state,
                   const std::vector<LootEntry>& salvageEntries,
                   uint8_t firstPickPlayer) {
    state.entries.clear();
    state.nextEntryId = 1;
    state.currentTurnPlayer = IsValidPlayer(firstPickPlayer) ? firstPickPlayer : 1;

    for (const auto& src : salvageEntries) {
        if (src.item.name.empty() || src.item.count <= 0) continue;
        if (state.nextEntryId == std::numeric_limits<uint32_t>::max()) break;
        LootEntry entry{};
        entry.entryId = state.nextEntryId++;
        entry.item = src.item;
        entry.collectedByPlayer = IsValidPlayer(src.collectedByPlayer) ? src.collectedByPlayer : 0;
        entry.claimed = false;
        entry.claimedByPlayer = 0;
        state.entries.push_back(std::move(entry));
    }
}

bool ClaimLootItem(LootTableState& state,
                   uint32_t entryId,
                   uint8_t playerIndex,
                   FleetProfile& targetFleet) {
    if (!IsValidPlayer(playerIndex) || state.currentTurnPlayer != playerIndex) {
        return false;
    }
    for (auto& entry : state.entries) {
        if (entry.entryId != entryId) continue;
        if (entry.claimed || entry.item.name.empty() || entry.item.count <= 0) {
            return false;
        }
        if (!MergeIntoStorage(targetFleet.portStorage, entry.item.name, entry.item.isShip, entry.item.count)) {
            return false;
        }
        entry.claimed = true;
        entry.claimedByPlayer = playerIndex;
        state.currentTurnPlayer = OtherPlayer(playerIndex);
        return true;
    }
    return false;
}

bool PassLootTurn(LootTableState& state, uint8_t playerIndex) {
    if (!IsValidPlayer(playerIndex) || state.currentTurnPlayer != playerIndex) {
        return false;
    }
    state.currentTurnPlayer = OtherPlayer(playerIndex);
    return true;
}

uint32_t AutoDistributeRemaining(LootTableState& state,
                                 FleetProfile& p1Fleet,
                                 FleetProfile& p2Fleet) {
    if (!IsValidPlayer(state.currentTurnPlayer)) {
        state.currentTurnPlayer = 1;
    }
    uint32_t distributed = 0;
    for (auto& entry : state.entries) {
        if (entry.claimed || entry.item.name.empty() || entry.item.count <= 0) {
            continue;
        }
        FleetProfile& target = (state.currentTurnPlayer == 1) ? p1Fleet : p2Fleet;
        if (!MergeIntoStorage(target.portStorage, entry.item.name, entry.item.isShip, entry.item.count)) {
            continue;
        }
        entry.claimed = true;
        entry.claimedByPlayer = state.currentTurnPlayer;
        state.currentTurnPlayer = OtherPlayer(state.currentTurnPlayer);
        ++distributed;
    }
    return distributed;
}

bool TransferItemBetweenPlayers(FleetProfile& fromFleet,
                                FleetProfile& toFleet,
                                const std::string& itemName,
                                bool isShip,
                                int32_t count,
                                bool fromPortStorage) {
    if (&fromFleet == &toFleet || itemName.empty() || count <= 0) {
        return false;
    }
    auto& srcStorage = fromPortStorage ? fromFleet.portStorage : fromFleet.mothershipCargo;
    auto& dstStorage = fromPortStorage ? toFleet.portStorage : toFleet.mothershipCargo;

    if (CountAvailableInStorage(srcStorage, itemName, isShip) < static_cast<int64_t>(count)) {
        return false;
    }
    if (!CanMergeIntoStorage(dstStorage, itemName, isShip, count)) {
        return false;
    }

    const int32_t removed = TakeFromStorage(srcStorage, itemName, isShip, count);
    if (removed != count) {
        return false;
    }
    return MergeIntoStorage(dstStorage, itemName, isShip, count);
}

uint32_t LoanItemForNextMission(LoanLedger& ledger,
                                uint8_t ownerPlayer,
                                FleetProfile& ownerFleet,
                                uint8_t borrowerPlayer,
                                FleetProfile& borrowerFleet,
                                const std::string& itemName,
                                bool isShip,
                                int32_t count) {
    if (!IsValidPlayer(ownerPlayer) || !IsValidPlayer(borrowerPlayer) || ownerPlayer == borrowerPlayer) {
        return 0;
    }
    if (count <= 0 || itemName.empty()) {
        return 0;
    }
    const int64_t inPort = CountAvailableInStorage(ownerFleet.portStorage, itemName, isShip);
    int64_t activelyBorrowed = 0;
    for (const auto& rec : ledger.records) {
        if (rec.active && rec.borrowerPlayer == ownerPlayer &&
            rec.isShip == isShip && EqualsIgnoreCase(rec.itemName, itemName) && rec.count > 0) {
            activelyBorrowed += rec.count;
        }
    }
    if (inPort - activelyBorrowed < static_cast<int64_t>(count)) {
        return 0;
    }
    if (ledger.nextLoanId == 0) {
        ledger.nextLoanId = 1;
    }
    uint32_t maxExistingId = 0;
    for (const auto& rec : ledger.records) {
        if (rec.loanId > maxExistingId) maxExistingId = rec.loanId;
    }
    const uint32_t loanId = (ledger.nextLoanId > maxExistingId)
                                ? ledger.nextLoanId
                                : (maxExistingId == std::numeric_limits<uint32_t>::max() ? 0u : maxExistingId + 1u);
    if (loanId == 0 || loanId == std::numeric_limits<uint32_t>::max()) {
        return 0;
    }
    if (!TransferItemBetweenPlayers(ownerFleet, borrowerFleet, itemName, isShip, count, true)) {
        return 0;
    }

    LoanRecord record{};
    record.loanId = loanId;
    record.itemName = itemName;
    record.isShip = isShip;
    record.count = count;
    record.ownerPlayer = ownerPlayer;
    record.borrowerPlayer = borrowerPlayer;
    record.active = true;
    ledger.records.push_back(std::move(record));
    ledger.nextLoanId = loanId + 1;
    return loanId;
}

LoanResolutionSummary ResolveLoansAfterMission(LoanLedger& ledger,
                                               FleetProfile& p1Fleet,
                                               FleetProfile& p2Fleet,
                                               bool p1MothershipDestroyed,
                                               bool p2MothershipDestroyed) {
    LoanResolutionSummary summary{};
    constexpr uint64_t kMaxInt32 = static_cast<uint64_t>(std::numeric_limits<int32_t>::max());
    uint64_t totalLossValue = 0;

    for (auto& record : ledger.records) {
        if (!record.active) continue;
        if (!IsValidPlayer(record.ownerPlayer) || !IsValidPlayer(record.borrowerPlayer) ||
            record.ownerPlayer == record.borrowerPlayer || record.itemName.empty() || record.count <= 0) {
            record.active = false;
            continue;
        }

        FleetProfile& ownerFleet = (record.ownerPlayer == 1) ? p1Fleet : p2Fleet;
        FleetProfile& borrowerFleet = (record.borrowerPlayer == 1) ? p1Fleet : p2Fleet;
        const bool borrowerDestroyed = (record.borrowerPlayer == 1) ? p1MothershipDestroyed : p2MothershipDestroyed;

        const int32_t maxReturn = std::min(record.count,
                                           MaxAddableToStorage(ownerFleet.portStorage, record.itemName, record.isShip));
        int32_t remainingToTake = maxReturn;
        int32_t recovered = 0;
        int32_t fromPortTotal = 0;
        int32_t fromMissionTotal = 0;

        if (remainingToTake > 0) {
            const int32_t fromPort = TakeFromStorage(borrowerFleet.portStorage, record.itemName, record.isShip, remainingToTake);
            recovered += fromPort;
            fromPortTotal += fromPort;
            remainingToTake -= fromPort;
        }

        if (!borrowerDestroyed && remainingToTake > 0) {
            const int32_t fromCargo = TakeFromStorage(borrowerFleet.mothershipCargo, record.itemName, record.isShip, remainingToTake);
            recovered += fromCargo;
            fromMissionTotal += fromCargo;
            remainingToTake -= fromCargo;
        }

        if (!record.isShip && remainingToTake > 0) {
            const int32_t fromFighters = TakeFromSurvivingFighterModules(borrowerFleet, record.itemName, remainingToTake);
            recovered += fromFighters;
            fromMissionTotal += fromFighters;
            remainingToTake -= fromFighters;
        }

        if (!borrowerDestroyed && !record.isShip && remainingToTake > 0) {
            const int32_t fromBaseMods = TakeFromModuleList(borrowerFleet.mothershipModules, record.itemName, remainingToTake);
            recovered += fromBaseMods;
            fromMissionTotal += fromBaseMods;
            remainingToTake -= fromBaseMods;
        }

        if (record.isShip && remainingToTake > 0) {
            const int32_t fromPilots = TakeBorrowedShipsFromPilots(
                borrowerFleet, record.itemName, remainingToTake, !borrowerDestroyed);
            recovered += fromPilots;
            fromMissionTotal += fromPilots;
            remainingToTake -= fromPilots;
        }

        if (recovered > 0) {
            MergeIntoStorage(ownerFleet.portStorage, record.itemName, record.isShip, recovered);
            summary.returnedCount += static_cast<uint32_t>(recovered);
            summary.returnedLoanIds.push_back(record.loanId);
            summary.returnedItems.push_back(ReturnedLoanItem{
                record.borrowerPlayer,
                record.ownerPlayer,
                record.itemName,
                record.isShip,
                fromPortTotal,
                fromMissionTotal
            });
        }

        const int32_t lost = record.count - recovered;
        if (lost > 0) {
            summary.lostCount += static_cast<uint32_t>(lost);
            summary.lostLoanIds.push_back(record.loanId);
            const uint64_t unitValue = static_cast<uint64_t>(LookupSalvageCreditValue(record.itemName.c_str()));
            const uint64_t lossValue = unitValue * static_cast<uint64_t>(lost);
            if (totalLossValue > kMaxInt32 - lossValue) {
                totalLossValue = kMaxInt32;
            } else {
                totalLossValue += lossValue;
            }
        }

        record.active = false;
    }

    summary.totalLostReplacementValue = static_cast<int32_t>(totalLossValue);
    return summary;
}

bool ContributeToSharedFund(FleetProfile& fleet, int32_t& inOutSharedCredits, int32_t amount) {
    if (amount <= 0 || inOutSharedCredits < 0 || fleet.credits < amount) {
        return false;
    }
    if (inOutSharedCredits > std::numeric_limits<int32_t>::max() - amount) {
        return false;
    }
    fleet.credits -= amount;
    inOutSharedCredits += amount;
    return true;
}

bool WithdrawFromSharedFund(FleetProfile& fleet, int32_t& inOutSharedCredits, int32_t amount) {
    if (amount <= 0 || inOutSharedCredits < amount) {
        return false;
    }
    if (fleet.credits > 0 && fleet.credits > std::numeric_limits<int32_t>::max() - amount) {
        return false;
    }
    inOutSharedCredits -= amount;
    fleet.credits += amount;
    return true;
}

std::string SerializeLoanLedger(const LoanLedger& ledger) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    oss << "[Meta]\n";
    oss << "schema=" << kLoanLedgerSchemaVersion << "\n";
    oss << "next_loan_id=" << (ledger.nextLoanId == 0 ? 1u : ledger.nextLoanId) << "\n\n";

    for (size_t i = 0; i < ledger.records.size(); ++i) {
        const auto& r = ledger.records[i];
        if (r.loanId == 0 || r.itemName.empty() || r.count <= 0) continue;
        oss << "[Loan." << i << "]\n";
        oss << "id=" << r.loanId << "\n";
        oss << "item=" << SanitizeToken(r.itemName) << "\n";
        oss << "kind=" << (r.isShip ? "ship" : "mod") << "\n";
        oss << "count=" << r.count << "\n";
        oss << "owner=" << static_cast<uint32_t>(r.ownerPlayer) << "\n";
        oss << "borrower=" << static_cast<uint32_t>(r.borrowerPlayer) << "\n";
        oss << "active=" << (r.active ? 1 : 0) << "\n\n";
    }

    return oss.str();
}

bool DeserializeLoanLedger(const std::string& text, LoanLedger& outLedger) {
    LoanLedger parsed{};
    bool sawMeta = false;
    bool hasSchema = false;
    bool hasNextLoanId = false;
    uint32_t schema = 0;

    enum class SectionKind { None, Meta, Loan };
    SectionKind sectionKind = SectionKind::None;
    PendingLoanParse pending{};
    std::set<uint32_t> seenIds;
    uint32_t maxLoanId = 0;

    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            if (sectionKind == SectionKind::Loan) {
                if (!FinalizePendingLoan(pending, seenIds, maxLoanId, parsed)) {
                    return false;
                }
            }
            const std::string section = Trim(trimmed.substr(1, trimmed.size() - 2));
            if (section == "Meta") {
                if (sawMeta) return false;
                sawMeta = true;
                sectionKind = SectionKind::Meta;
            } else if (ParseLoanSectionIndex(section)) {
                pending = PendingLoanParse{};
                sectionKind = SectionKind::Loan;
            } else {
                return false;
            }
            continue;
        }

        if (sectionKind == SectionKind::None) return false;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = Trim(trimmed.substr(0, eq));
        const std::string val = Trim(trimmed.substr(eq + 1));

        if (sectionKind == SectionKind::Meta) {
            if (key == "schema") {
                if (hasSchema || !ParseStrictUint32(val, schema)) return false;
                hasSchema = true;
            } else if (key == "next_loan_id") {
                if (hasNextLoanId || !ParseStrictUint32(val, parsed.nextLoanId)) return false;
                hasNextLoanId = true;
            } else {
                return false;
            }
        } else if (sectionKind == SectionKind::Loan) {
            if (key == "id") {
                if (pending.hasId || !ParseStrictUint32(val, pending.record.loanId)) return false;
                pending.hasId = true;
            } else if (key == "item") {
                if (pending.hasItem || val.empty()) return false;
                pending.record.itemName = val;
                pending.hasItem = true;
            } else if (key == "kind") {
                if (pending.hasKind) return false;
                std::string low = val;
                for (char& ch : low) {
                    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                }
                if (low == "ship") {
                    pending.record.isShip = true;
                } else if (low == "mod") {
                    pending.record.isShip = false;
                } else {
                    return false;
                }
                pending.hasKind = true;
            } else if (key == "count") {
                if (pending.hasCount || !ParseStrictInt32(val, pending.record.count) || pending.record.count <= 0) {
                    return false;
                }
                pending.hasCount = true;
            } else if (key == "owner") {
                uint32_t p = 0;
                if (pending.hasOwner || !ParseStrictUint32(val, p) || p > 255 || !IsValidPlayer(static_cast<uint8_t>(p))) {
                    return false;
                }
                pending.record.ownerPlayer = static_cast<uint8_t>(p);
                pending.hasOwner = true;
            } else if (key == "borrower") {
                uint32_t p = 0;
                if (pending.hasBorrower || !ParseStrictUint32(val, p) || p > 255 || !IsValidPlayer(static_cast<uint8_t>(p))) {
                    return false;
                }
                pending.record.borrowerPlayer = static_cast<uint8_t>(p);
                pending.hasBorrower = true;
            } else if (key == "active") {
                if (pending.hasActive || !ParseStrictBool(val, pending.record.active)) return false;
                pending.hasActive = true;
            } else {
                return false;
            }
        }
    }

    if (sectionKind == SectionKind::Loan) {
        if (!FinalizePendingLoan(pending, seenIds, maxLoanId, parsed)) {
            return false;
        }
    }

    if (!sawMeta || !hasSchema || !hasNextLoanId) return false;
    if (schema != kLoanLedgerSchemaVersion) return false;
    if (parsed.nextLoanId == 0 || parsed.nextLoanId <= maxLoanId) return false;

    outLedger = std::move(parsed);
    return true;
}

namespace {

bool ParseLootSectionIndex(const std::string& section) {
    static constexpr const char kPrefix[] = "Loot.";
    constexpr size_t kPrefixLen = sizeof(kPrefix) - 1;
    if (section.size() <= kPrefixLen || section.compare(0, kPrefixLen, kPrefix) != 0) {
        return false;
    }
    uint32_t idx = 0;
    return ParseStrictUint32(section.substr(kPrefixLen), idx);
}

struct PendingLootParse {
    LootEntry entry{};
    bool hasId = false;
    bool hasItem = false;
    bool hasKind = false;
    bool hasCount = false;
    bool hasCollectedBy = false;
    bool hasClaimed = false;
    bool hasClaimedBy = false;
};

bool FinalizePendingLoot(const PendingLootParse& pending,
                         std::set<uint32_t>& seenIds,
                         uint32_t& maxEntryId,
                         LootTableState& target) {
    if (!pending.hasId || !pending.hasItem || !pending.hasKind || !pending.hasCount ||
        !pending.hasCollectedBy || !pending.hasClaimed || !pending.hasClaimedBy) {
        return false;
    }
    const LootEntry& e = pending.entry;
    if (e.entryId == 0 || e.item.name.empty() || e.item.count <= 0) return false;
    if (e.collectedByPlayer > 2) return false;
    if (e.claimed) {
        if (!IsValidPlayer(e.claimedByPlayer)) return false;
    } else {
        if (e.claimedByPlayer != 0) return false;
    }
    if (!seenIds.insert(e.entryId).second) return false;
    if (e.entryId > maxEntryId) maxEntryId = e.entryId;
    target.entries.push_back(e);
    return true;
}

void ExtractSingleSideSalvage(const std::vector<FleetInventoryItem>& preCargo,
                              std::vector<FleetInventoryItem>& postCargo,
                              uint8_t playerIndex,
                              std::vector<LootEntry>& outEntries) {
    struct KeyCount {
        std::string canonicalName;
        bool isShip = false;
        int64_t postTotal = 0;
        int64_t preTotal = 0;
    };
    std::vector<KeyCount> items;
    auto findItem = [&](const std::string& name, bool isShip) -> KeyCount* {
        for (auto& kc : items) {
            if (kc.isShip == isShip && EqualsIgnoreCase(kc.canonicalName, name)) return &kc;
        }
        return nullptr;
    };

    for (const auto& it : postCargo) {
        if (it.name.empty() || it.count <= 0) continue;
        if (auto* kc = findItem(it.name, it.isShip)) {
            kc->postTotal += it.count;
        } else {
            items.push_back(KeyCount{ it.name, it.isShip, it.count, 0 });
        }
    }
    for (const auto& it : preCargo) {
        if (it.name.empty() || it.count <= 0) continue;
        if (auto* kc = findItem(it.name, it.isShip)) {
            kc->preTotal += it.count;
        }
    }

    constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
    for (const auto& kc : items) {
        if (kc.postTotal <= kc.preTotal) continue;
        const int32_t delta = static_cast<int32_t>(std::min<int64_t>(kc.postTotal - kc.preTotal, kMaxInt32));
        const int32_t taken = TakeFromStorage(postCargo, kc.canonicalName, kc.isShip, delta);
        if (taken > 0) {
            LootEntry entry{};
            entry.entryId = 0;
            entry.item = FleetInventoryItem{ kc.canonicalName, taken, kc.isShip };
            entry.collectedByPlayer = playerIndex;
            entry.claimed = false;
            entry.claimedByPlayer = 0;
            outEntries.push_back(std::move(entry));
        }
    }
}

} // namespace

std::string SerializeLootTable(const LootTableState& state) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    const uint8_t turn = IsValidPlayer(state.currentTurnPlayer) ? state.currentTurnPlayer : 1u;
    uint32_t nextId = (state.nextEntryId == 0) ? 1u : state.nextEntryId;
    for (const auto& e : state.entries) {
        if (e.entryId >= nextId && e.entryId < std::numeric_limits<uint32_t>::max()) {
            nextId = e.entryId + 1u;
        }
    }

    oss << "[Meta]\n";
    oss << "schema=" << kLootTableSchemaVersion << "\n";
    oss << "current_turn=" << static_cast<uint32_t>(turn) << "\n";
    oss << "next_entry_id=" << nextId << "\n\n";

    size_t idx = 0;
    for (const auto& e : state.entries) {
        if (e.entryId == 0 || e.item.name.empty() || e.item.count <= 0) continue;
        std::string safeName = e.item.name;
        for (char& ch : safeName) {
            if (ch == '\r' || ch == '\n') ch = ' ';
        }
        oss << "[Loot." << idx++ << "]\n";
        oss << "id=" << e.entryId << "\n";
        oss << "item=" << safeName << "\n";
        oss << "kind=" << (e.item.isShip ? "ship" : "mod") << "\n";
        oss << "count=" << e.item.count << "\n";
        oss << "collected_by=" << static_cast<uint32_t>(e.collectedByPlayer) << "\n";
        oss << "claimed=" << (e.claimed ? 1 : 0) << "\n";
        oss << "claimed_by=" << static_cast<uint32_t>(e.claimedByPlayer) << "\n\n";
    }

    return oss.str();
}

bool DeserializeLootTable(const std::string& text, LootTableState& outState) {
    LootTableState parsed{};
    bool sawMeta = false;
    bool hasSchema = false;
    bool hasTurn = false;
    bool hasNextId = false;
    uint32_t schema = 0;

    enum class SectionKind { None, Meta, Loot };
    SectionKind sectionKind = SectionKind::None;
    PendingLootParse pending{};
    std::set<uint32_t> seenIds;
    uint32_t maxEntryId = 0;

    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            if (sectionKind == SectionKind::Loot) {
                if (!FinalizePendingLoot(pending, seenIds, maxEntryId, parsed)) {
                    return false;
                }
            }
            const std::string section = Trim(trimmed.substr(1, trimmed.size() - 2));
            if (section == "Meta") {
                if (sawMeta) return false;
                sawMeta = true;
                sectionKind = SectionKind::Meta;
            } else if (ParseLootSectionIndex(section)) {
                pending = PendingLootParse{};
                sectionKind = SectionKind::Loot;
            } else {
                return false;
            }
            continue;
        }

        if (sectionKind == SectionKind::None) return false;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = Trim(trimmed.substr(0, eq));
        const std::string val = Trim(trimmed.substr(eq + 1));

        if (sectionKind == SectionKind::Meta) {
            if (key == "schema") {
                if (hasSchema || !ParseStrictUint32(val, schema)) return false;
                hasSchema = true;
            } else if (key == "current_turn") {
                uint32_t t = 0;
                if (hasTurn || !ParseStrictUint32(val, t) || t > 255 || !IsValidPlayer(static_cast<uint8_t>(t))) {
                    return false;
                }
                parsed.currentTurnPlayer = static_cast<uint8_t>(t);
                hasTurn = true;
            } else if (key == "next_entry_id") {
                if (hasNextId || !ParseStrictUint32(val, parsed.nextEntryId)) return false;
                hasNextId = true;
            } else {
                return false;
            }
        } else if (sectionKind == SectionKind::Loot) {
            if (key == "id") {
                if (pending.hasId || !ParseStrictUint32(val, pending.entry.entryId)) return false;
                pending.hasId = true;
            } else if (key == "item") {
                if (pending.hasItem || val.empty()) return false;
                pending.entry.item.name = val;
                pending.hasItem = true;
            } else if (key == "kind") {
                if (pending.hasKind) return false;
                std::string low = val;
                for (char& ch : low) {
                    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                }
                if (low == "ship") {
                    pending.entry.item.isShip = true;
                } else if (low == "mod") {
                    pending.entry.item.isShip = false;
                } else {
                    return false;
                }
                pending.hasKind = true;
            } else if (key == "count") {
                if (pending.hasCount || !ParseStrictInt32(val, pending.entry.item.count) || pending.entry.item.count <= 0) {
                    return false;
                }
                pending.hasCount = true;
            } else if (key == "collected_by") {
                uint32_t p = 0;
                if (pending.hasCollectedBy || !ParseStrictUint32(val, p) || p > 2) return false;
                pending.entry.collectedByPlayer = static_cast<uint8_t>(p);
                pending.hasCollectedBy = true;
            } else if (key == "claimed") {
                if (pending.hasClaimed || !ParseStrictBool(val, pending.entry.claimed)) return false;
                pending.hasClaimed = true;
            } else if (key == "claimed_by") {
                uint32_t p = 0;
                if (pending.hasClaimedBy || !ParseStrictUint32(val, p) || p > 2) return false;
                pending.entry.claimedByPlayer = static_cast<uint8_t>(p);
                pending.hasClaimedBy = true;
            } else {
                return false;
            }
        }
    }

    if (sectionKind == SectionKind::Loot) {
        if (!FinalizePendingLoot(pending, seenIds, maxEntryId, parsed)) {
            return false;
        }
    }

    if (!sawMeta || !hasSchema || !hasTurn || !hasNextId) return false;
    if (schema != kLootTableSchemaVersion) return false;
    if (parsed.nextEntryId == 0 || parsed.nextEntryId <= maxEntryId) return false;

    outState = std::move(parsed);
    return true;
}

std::vector<LootEntry> ExtractMissionSalvageDelta(
    const std::vector<FleetInventoryItem>& preP1Cargo,
    std::vector<FleetInventoryItem>& inOutPostP1Cargo,
    const std::vector<FleetInventoryItem>& preP2Cargo,
    std::vector<FleetInventoryItem>& inOutPostP2Cargo) {
    std::vector<LootEntry> out;
    ExtractSingleSideSalvage(preP1Cargo, inOutPostP1Cargo, 1u, out);
    ExtractSingleSideSalvage(preP2Cargo, inOutPostP2Cargo, 2u, out);
    return out;
}

namespace {

void ExtractSingleFleetSalvage(const FleetProfile& preFleet,
                               FleetProfile& postFleet,
                               uint8_t playerIndex,
                               const LoanResolutionSummary* resolvedLoans,
                               std::vector<LootEntry>& outEntries) {
    struct KeyCount {
        std::string canonicalName;
        bool isShip = false;
        int64_t postTotal = 0;
        int64_t preTotal = 0;
    };
    std::vector<KeyCount> items;
    auto findOrAdd = [&](const std::string& name, bool isShip) -> KeyCount* {
        if (name.empty()) return nullptr;
        for (auto& kc : items) {
            if (kc.isShip == isShip && EqualsIgnoreCase(kc.canonicalName, name)) return &kc;
        }
        items.push_back(KeyCount{ name, isShip, 0, 0 });
        return &items.back();
    };
    auto addFleetMissionState = [&](const FleetProfile& fleet, bool isPost) {
        for (const auto& it : fleet.mothershipCargo) {
            if (it.name.empty() || it.count <= 0) continue;
            if (auto* kc = findOrAdd(it.name, it.isShip)) {
                if (isPost) kc->postTotal += it.count;
                else kc->preTotal += it.count;
            }
        }
        for (const auto& mod : fleet.mothershipModules) {
            if (mod.empty()) continue;
            if (auto* kc = findOrAdd(mod, false)) {
                if (isPost) kc->postTotal += 1;
                else kc->preTotal += 1;
            }
        }
        for (const auto& p : fleet.pilots) {
            if (p.dead) continue;
            for (const auto& mod : p.mountedModules) {
                if (mod.empty()) continue;
                if (auto* kc = findOrAdd(mod, false)) {
                    if (isPost) kc->postTotal += 1;
                    else kc->preTotal += 1;
                }
            }
            if (!p.isMothershipPilot && !p.shipHull.empty()) {
                if (auto* kc = findOrAdd(p.shipHull, true)) {
                    if (isPost) kc->postTotal += 1;
                    else kc->preTotal += 1;
                }
            }
        }
    };

    addFleetMissionState(postFleet, true);
    addFleetMissionState(preFleet, false);

    if (resolvedLoans) {
        for (const auto& ret : resolvedLoans->returnedItems) {
            if (ret.borrowerPlayer != playerIndex || ret.recoveredFromMissionState <= 0) continue;
            for (auto& kc : items) {
                if (kc.isShip == ret.isShip && EqualsIgnoreCase(kc.canonicalName, ret.itemName)) {
                    kc.preTotal = std::max<int64_t>(0, kc.preTotal - ret.recoveredFromMissionState);
                    break;
                }
            }
        }
    }

    constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
    for (const auto& kc : items) {
        if (kc.postTotal <= kc.preTotal) continue;
        const int32_t delta = static_cast<int32_t>(std::min<int64_t>(kc.postTotal - kc.preTotal, kMaxInt32));
        const int32_t taken = TakeFromStorage(postFleet.mothershipCargo, kc.canonicalName, kc.isShip, delta);
        if (taken > 0) {
            LootEntry entry{};
            entry.entryId = 0;
            entry.item = FleetInventoryItem{ kc.canonicalName, taken, kc.isShip };
            entry.collectedByPlayer = playerIndex;
            entry.claimed = false;
            entry.claimedByPlayer = 0;
            outEntries.push_back(std::move(entry));
        }
    }
}

} // namespace

std::vector<LootEntry> ExtractMissionSalvageDelta(
    const FleetProfile& preP1Fleet,
    FleetProfile& inOutPostP1Fleet,
    const FleetProfile& preP2Fleet,
    FleetProfile& inOutPostP2Fleet,
    const LoanResolutionSummary* resolvedLoans) {
    std::vector<LootEntry> out;
    ExtractSingleFleetSalvage(preP1Fleet, inOutPostP1Fleet, 1u, resolvedLoans, out);
    ExtractSingleFleetSalvage(preP2Fleet, inOutPostP2Fleet, 2u, resolvedLoans, out);
    return out;
}

} // namespace swmp
