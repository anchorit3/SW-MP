#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

/// Briefing delivery mode for a co-op contract mail entry.
enum class ContractBriefingType : uint8_t {
    Upfront = 0,
    LiveRadioMeeting = 1,
};

/// Static inbox message describing a co-op contract available in the Port mail UI.
struct ContractMailEntry {
    std::string contractId;
    std::string senderCallsign;
    ContractBriefingType briefingType = ContractBriefingType::Upfront;
    std::string titlePl;
    std::string titleEn;
    std::string bodyPl;
    std::string bodyEn;
    std::vector<std::string> prerequisiteIds;
    int32_t rewardCredits = 0;
    uint8_t difficulty = 1;
    uint8_t suggestedPlayers = 2;
};

/// Persistent player inbox tracking state for co-op contract mails.
struct MailInboxState {
    std::vector<std::string> readIds;
    std::vector<std::string> acceptedIds;
    std::vector<std::string> declinedIds;
    std::vector<std::string> completedIds;
};

/// Returns contract mails backed by ContractCatalog (only playable catalog contracts are included).
const std::vector<ContractMailEntry>& GetDefaultContractMails();

/// Returns mails available under ContractCatalog::IsContractAvailable using completedIds, state.completedIds, and active debt status.
std::vector<ContractMailEntry> GetAvailableMails(const MailInboxState& state,
                                                 const std::vector<std::string>& completedIds,
                                                 bool hasActiveDebt = false);

/// Marks a contract mail as read (case-insensitive, idempotent).
void MarkMailRead(MailInboxState& state, const std::string& contractId);

/// Marks a contract mail as accepted (marks read and clears any declined flag).
void MarkMailAccepted(MailInboxState& state, const std::string& contractId);

/// Marks a contract mail as declined (marks read and clears any accepted flag).
void MarkMailDeclined(MailInboxState& state, const std::string& contractId);

/// Marks a contract mail as completed (marks read and clears any declined flag).
void MarkMailCompleted(MailInboxState& state, const std::string& contractId);

/// Returns true if the contract mail is marked read.
bool IsMailRead(const MailInboxState& state, const std::string& contractId);

/// Returns true if the contract mail is marked accepted.
bool IsMailAccepted(const MailInboxState& state, const std::string& contractId);

/// Returns true if the contract mail is marked declined.
bool IsMailDeclined(const MailInboxState& state, const std::string& contractId);

/// Returns true if the contract mail is marked completed in inbox state.
bool IsMailCompleted(const MailInboxState& state, const std::string& contractId);

/// Serializes MailInboxState into a deterministic INI document.
std::string SerializeContractMailState(const MailInboxState& state);

/// Parses a serialized ContractMail INI document. Returns false if header or schema is invalid.
bool DeserializeContractMailState(const std::string& text, MailInboxState& outState);

} // namespace swmp
