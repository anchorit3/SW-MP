#include "ContractMail.h"
#include "ContractCatalog.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace swmp {

namespace {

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

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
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

bool ContainsId(const std::vector<std::string>& ids, const std::string& target) {
    for (const auto& id : ids) {
        if (EqualsIgnoreCase(id, target)) {
            return true;
        }
    }
    return false;
}

void AddUniqueId(std::vector<std::string>& ids, const std::string& rawId) {
    const std::string id = Trim(rawId);
    if (id.empty() || ContainsId(ids, id)) return;
    ids.push_back(id);
}

void RemoveId(std::vector<std::string>& ids, const std::string& rawId) {
    const std::string id = Trim(rawId);
    if (id.empty()) return;
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](const std::string& item) {
        return EqualsIgnoreCase(item, id);
    }), ids.end());
}

std::string JoinIds(const std::vector<std::string>& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size(); ++i) {
        if (i > 0) out += ',';
        out += ids[i];
    }
    return out;
}

std::vector<std::string> SplitIds(const std::string& value) {
    std::vector<std::string> out;
    std::istringstream iss(value);
    std::string token;
    while (std::getline(iss, token, ',')) {
        AddUniqueId(out, token);
    }
    return out;
}

bool ParseSchemaVersion(const std::string& value, uint32_t& outVersion) {
    const std::string trimmed = Trim(value);
    if (trimmed.empty()) return false;
    uint32_t result = 0;
    for (char ch : trimmed) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) return false;
        const uint32_t digit = static_cast<uint32_t>(ch - '0');
        if (result > (UINT32_MAX - digit) / 10u) return false;
        result = result * 10u + digit;
    }
    outVersion = result;
    return true;
}

} // namespace

struct MailPresentationMeta {
    const char* contractId;
    const char* senderCallsign;
    ContractBriefingType briefingType;
    const char* titleEn;
    const char* bodyEn;
    uint8_t difficulty;
    uint8_t suggestedPlayers;
};

const MailPresentationMeta* FindPresentationMeta(const std::string& contractId) {
    static constexpr MailPresentationMeta kMeta[] = {
        {
            "coop_contract_01",
            "Corinth Dispatch",
            ContractBriefingType::Upfront,
            "Clear the Corinth Route",
            "Pirates have blockaded the Corinth trade route. Launch both wings and destroy the raider squadron.",
            1,
            2,
        },
        {
            "coop_contract_02",
            "Frontier Intel",
            ContractBriefingType::Upfront,
            "Pirate Outpost Assault",
            "With the route cleared, strike the pirate outpost in Red Frontier and eliminate its defenders.",
            2,
            2,
        },
        {
            "coop_contract_recovery",
            "Sector Patrol",
            ContractBriefingType::Upfront,
            "Security Patrol",
            "Easy recovery contract: clear three pirate scouts along the trade lane.",
            1,
            2,
        },
        {
            "coop_contract_debt",
            "Star Wolves Patron",
            ContractBriefingType::LiveRadioMeeting,
            "Debt Repayment: Wolf Squadron",
            "Complete this contract to clear all active debt with a symbolic ammunition refund.",
            3,
            2,
        },
        {
            "coop_contract_03",
            "Corinth Syndicate Intel",
            ContractBriefingType::LiveRadioMeeting,
            "Corporate Convoy Ambush",
            "Intercept an armed syndicate convoy in Sirius Sector and repel its portal reinforcements.",
            3,
            2,
        },
        {
            "coop_contract_04",
            "Star Wolves Patron",
            ContractBriefingType::LiveRadioMeeting,
            "Wolf Contract: Berserk Nest",
            "A Star Wolves patron requests clearing a heavy pirate nest in the Ash Belt across two waves.",
            4,
            2,
        },
        {
            "coop_contract_05",
            "Precursor Signal Relay",
            ContractBriefingType::LiveRadioMeeting,
            "Echo of the Star Hammer",
            "A mysterious Precursor echo draws three escalating hostile squadrons. Hold both motherships.",
            5,
            2,
        },
    };
    for (const auto& m : kMeta) {
        if (EqualsIgnoreCase(m.contractId, contractId)) {
            return &m;
        }
    }
    return nullptr;
}

const std::vector<ContractMailEntry>& GetDefaultContractMails() {
    static const std::vector<ContractMailEntry> kMails = []() {
        std::vector<ContractMailEntry> built;
        for (const auto& contract : GetContractCatalog()) {
            ContractMailEntry entry;
            entry.contractId = contract.contractId;
            entry.titlePl = contract.title;
            entry.bodyPl = contract.briefing;
            entry.rewardCredits = contract.rewardCreditsTotal;
            if (!contract.prerequisiteContractId.empty()) {
                entry.prerequisiteIds.push_back(contract.prerequisiteContractId);
            }
            if (const MailPresentationMeta* meta = FindPresentationMeta(contract.contractId)) {
                entry.senderCallsign = meta->senderCallsign;
                entry.briefingType = meta->briefingType;
                entry.titleEn = meta->titleEn;
                entry.bodyEn = meta->bodyEn;
                entry.difficulty = meta->difficulty;
                entry.suggestedPlayers = meta->suggestedPlayers;
            } else {
                entry.senderCallsign = "Contract Dispatch";
                entry.briefingType = ContractBriefingType::Upfront;
                entry.titleEn = contract.title;
                entry.bodyEn = contract.briefing;
                entry.difficulty = 1;
                entry.suggestedPlayers = 2;
            }
            built.push_back(std::move(entry));
        }
        return built;
    }();
    return kMails;
}

std::vector<ContractMailEntry> GetAvailableMails(const MailInboxState& state,
                                                 const std::vector<std::string>& completedIds,
                                                 bool hasActiveDebt) {
    std::vector<std::string> allCompleted;
    allCompleted.reserve(completedIds.size() + state.completedIds.size());
    for (const auto& id : completedIds) {
        AddUniqueId(allCompleted, id);
    }
    for (const auto& id : state.completedIds) {
        AddUniqueId(allCompleted, id);
    }

    std::vector<ContractMailEntry> result;
    for (const auto& mail : GetDefaultContractMails()) {
        const ContractDefinition* contract = FindContractById(mail.contractId);
        if (contract && IsContractAvailable(*contract, hasActiveDebt, allCompleted)) {
            result.push_back(mail);
        }
    }
    return result;
}

void MarkMailRead(MailInboxState& state, const std::string& contractId) {
    AddUniqueId(state.readIds, contractId);
}

void MarkMailAccepted(MailInboxState& state, const std::string& contractId) {
    AddUniqueId(state.readIds, contractId);
    RemoveId(state.declinedIds, contractId);
    AddUniqueId(state.acceptedIds, contractId);
}

void MarkMailDeclined(MailInboxState& state, const std::string& contractId) {
    AddUniqueId(state.readIds, contractId);
    RemoveId(state.acceptedIds, contractId);
    AddUniqueId(state.declinedIds, contractId);
}

void MarkMailCompleted(MailInboxState& state, const std::string& contractId) {
    AddUniqueId(state.readIds, contractId);
    RemoveId(state.declinedIds, contractId);
    AddUniqueId(state.completedIds, contractId);
}

bool IsMailRead(const MailInboxState& state, const std::string& contractId) {
    return ContainsId(state.readIds, Trim(contractId));
}

bool IsMailAccepted(const MailInboxState& state, const std::string& contractId) {
    return ContainsId(state.acceptedIds, Trim(contractId));
}

bool IsMailDeclined(const MailInboxState& state, const std::string& contractId) {
    return ContainsId(state.declinedIds, Trim(contractId));
}

bool IsMailCompleted(const MailInboxState& state, const std::string& contractId) {
    return ContainsId(state.completedIds, Trim(contractId));
}

std::string SerializeContractMailState(const MailInboxState& state) {
    std::ostringstream oss;
    oss << "[ContractMail]\n";
    oss << "schema=1\n";
    oss << "read=" << JoinIds(state.readIds) << "\n";
    oss << "accepted=" << JoinIds(state.acceptedIds) << "\n";
    oss << "declined=" << JoinIds(state.declinedIds) << "\n";
    oss << "completed=" << JoinIds(state.completedIds) << "\n";
    return oss.str();
}

bool DeserializeContractMailState(const std::string& text, MailInboxState& outState) {
    MailInboxState parsed;
    bool inSection = false;
    bool sawHeader = false;
    bool sawSchema = false;

    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            const std::string section = ToLower(Trim(line.substr(1, line.size() - 2)));
            inSection = (section == "contractmail");
            if (inSection) {
                sawHeader = true;
            }
            continue;
        }
        if (!inSection) {
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            return false;
        }
        const std::string key = ToLower(Trim(line.substr(0, eq)));
        const std::string val = Trim(line.substr(eq + 1));
        if (key == "schema") {
            uint32_t version = 0;
            if (!ParseSchemaVersion(val, version) || version != 1u) {
                return false;
            }
            sawSchema = true;
        } else if (key == "read") {
            parsed.readIds = SplitIds(val);
        } else if (key == "accepted") {
            parsed.acceptedIds = SplitIds(val);
        } else if (key == "declined") {
            parsed.declinedIds = SplitIds(val);
        } else if (key == "completed") {
            parsed.completedIds = SplitIds(val);
        }
    }

    if (!sawHeader || !sawSchema) {
        return false;
    }
    outState = parsed;
    return true;
}

} // namespace swmp
