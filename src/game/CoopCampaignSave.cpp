#include "CoopCampaignSave.h"
#include "HangarCatalog.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <locale>
#include <sstream>

namespace swmp {

namespace {

constexpr const char* kBeginFleet1   = "<<<BEGIN_FLEET_1>>>";
constexpr const char* kEndFleet1     = "<<<END_FLEET_1>>>";
constexpr const char* kBeginFleet2   = "<<<BEGIN_FLEET_2>>>";
constexpr const char* kEndFleet2     = "<<<END_FLEET_2>>>";
constexpr const char* kBeginMercPool = "<<<BEGIN_MERCENARY_POOL>>>";
constexpr const char* kEndMercPool   = "<<<END_MERCENARY_POOL>>>";
constexpr const char* kBeginLoans    = "<<<BEGIN_LOAN_LEDGER>>>";
constexpr const char* kEndLoans      = "<<<END_LOAN_LEDGER>>>";
constexpr const char* kBeginMail     = "<<<BEGIN_CONTRACT_MAIL>>>";
constexpr const char* kEndMail       = "<<<END_CONTRACT_MAIL>>>";
constexpr const char* kBeginLoot     = "<<<BEGIN_LOOT_TABLE>>>";
constexpr const char* kEndLoot       = "<<<END_LOOT_TABLE>>>";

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

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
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

std::string SanitizeValue(std::string s) {
    for (char& ch : s) {
        if (ch == '\r' || ch == '\n') ch = ' ';
    }
    return Trim(s);
}

std::string JoinCsv(const std::vector<std::string>& items) {
    std::string out;
    for (const auto& item : items) {
        std::string tok = SanitizeValue(item);
        for (char& ch : tok) {
            if (ch == ',') ch = '_';
        }
        if (tok.empty()) continue;
        if (!out.empty()) out.push_back(',');
        out += tok;
    }
    return out;
}

std::vector<std::string> SplitCsv(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t comma = s.find(',', pos);
        const std::string part = Trim(comma == std::string::npos ? s.substr(pos) : s.substr(pos, comma - pos));
        if (!part.empty()) {
            out.push_back(part);
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

bool ParseUint32(const std::string& s, uint32_t& outVal) {
    const std::string t = Trim(s);
    if (t.empty() || t[0] == '-' || t[0] == '+') return false;
    try {
        size_t idx = 0;
        const unsigned long long v = std::stoull(t, &idx, 10);
        if (idx != t.size() || v > 0xFFFFFFFFull) return false;
        outVal = static_cast<uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool ParseInt32(const std::string& s, int32_t& outVal) {
    const std::string t = Trim(s);
    if (t.empty()) return false;
    try {
        size_t idx = 0;
        const long long v = std::stoll(t, &idx, 10);
        if (idx != t.size() || v < INT32_MIN || v > INT32_MAX) return false;
        outVal = static_cast<int32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

std::string BuildCanonicalPairKey(const std::string& p1Name, const std::string& p2Name) {
    std::string a = ToLowerAscii(SanitizeValue(p1Name));
    std::string b = ToLowerAscii(SanitizeValue(p2Name));
    if (a > b) std::swap(a, b);
    return a + "|" + b;
}

bool IsValidXmlHullName(const std::string& hull) {
    if (hull.empty()) return false;
    if (hull.size() >= 3 && hull[0] == 'M' && hull[1] == 'P' && hull[2] == '_') {
        return false;
    }
    return true;
}

uint64_t Fnv1a64(const std::string& data) {
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char ch : data) {
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string ExtractBlock(const std::string& text, const char* beginTag, const char* endTag, bool& outFound) {
    outFound = false;
    const size_t b = text.find(beginTag);
    if (b == std::string::npos) return {};
    const size_t contentStart = text.find('\n', b);
    if (contentStart == std::string::npos) return {};
    const size_t e = text.find(endTag, contentStart + 1);
    if (e == std::string::npos) return {};
    outFound = true;
    return text.substr(contentStart + 1, e - (contentStart + 1));
}

bool HasAnyBlockTag(const std::string& text, const char* beginTag, const char* endTag) {
    return text.find(beginTag) != std::string::npos || text.find(endTag) != std::string::npos;
}

FleetProfile* GetFleetForPlayer(CoopCampaignSave& save, uint8_t playerIndex) {
    if (playerIndex == 1u) return &save.player1Fleet;
    if (playerIndex == 2u) return &save.player2Fleet;
    return nullptr;
}

bool HasStorageItem(const std::vector<FleetInventoryItem>& storage,
                    const std::string& itemName,
                    bool isShip,
                    int32_t count) {
    if (itemName.empty() || count <= 0) return false;
    int64_t total = 0;
    for (const auto& it : storage) {
        if (it.isShip == isShip && EqualsIgnoreCase(it.name, itemName) && it.count > 0) {
            total += it.count;
            if (total >= count) return true;
        }
    }
    return false;
}

bool ConsumeStorageItem(std::vector<FleetInventoryItem>& storage,
                        const std::string& itemName,
                        bool isShip,
                        int32_t count) {
    if (!HasStorageItem(storage, itemName, isShip, count)) return false;
    int32_t remaining = count;
    for (auto it = storage.begin(); it != storage.end() && remaining > 0; ) {
        if (it->isShip == isShip && EqualsIgnoreCase(it->name, itemName) && it->count > 0) {
            const int32_t take = std::min(remaining, it->count);
            it->count -= take;
            remaining -= take;
            if (it->count <= 0) {
                it = storage.erase(it);
                continue;
            }
        }
        ++it;
    }
    return remaining == 0;
}

void AddStorageItem(std::vector<FleetInventoryItem>& storage,
                    const std::string& itemName,
                    bool isShip,
                    int32_t count) {
    if (itemName.empty() || count <= 0) return;
    for (auto& it : storage) {
        if (it.isShip == isShip && EqualsIgnoreCase(it.name, itemName)) {
            it.count += count;
            return;
        }
    }
    storage.push_back(FleetInventoryItem{ itemName, count, isShip });
}

void AppendBlock(std::ostringstream& oss, const char* beginTag, const std::string& body, const char* endTag) {
    oss << "\n" << beginTag << "\n" << body;
    if (!body.empty() && body.back() != '\n') oss << "\n";
    oss << endTag << "\n";
}

void EraseDeadPilotById(FleetProfile& fleet, const std::string& id, const std::string& xml) {
    fleet.pilots.erase(
        std::remove_if(fleet.pilots.begin(), fleet.pilots.end(),
                       [&](const FleetPilotProfile& p) {
                           return p.dead &&
                                  (EqualsIgnoreCase(p.pilotId, id) ||
                                   (!xml.empty() && EqualsIgnoreCase(p.pilotId, xml)));
                       }),
        fleet.pilots.end());
}

void MergeExportedFleet(FleetProfile& dst, const FleetProfile& src, int32_t rewardShare) {
    if (IsValidXmlHullName(src.mothershipHull)) {
        dst.mothershipHull = src.mothershipHull;
    }
    if (!src.mothershipModules.empty() || !src.mothershipHull.empty()) {
        dst.mothershipModules = src.mothershipModules;
    }
    // Always sync cargo unconditionally so emptying the hold is persisted.
    dst.mothershipCargo = src.mothershipCargo;
    // Values < 0 mean side credits could not be read from the engine (e.g. non-local team on Host).
    if (src.credits >= 0) {
        dst.credits = src.credits;
    }
    dst.credits += rewardShare;

    for (const auto& sp : src.pilots) {
        if (sp.pilotId.empty()) continue;
        bool matched = false;
        for (auto& dp : dst.pilots) {
            if (EqualsIgnoreCase(dp.pilotId, sp.pilotId)) {
                matched = true;
                // Never resurrect a pilot already marked dead by RescuePod destruction
                if (dp.dead) break;
                dp.docked = sp.docked;
                dp.isMothershipPilot = sp.isMothershipPilot || dp.isMothershipPilot;
                if (IsValidXmlHullName(sp.shipHull)) {
                    dp.shipHull = sp.shipHull;
                }
                if (sp.experience > dp.experience) {
                    dp.experience = sp.experience;
                }
                // Always sync mounted modules so unmounting in hangar is persisted.
                dp.mountedModules = sp.mountedModules;
                if (!sp.passivePerks.empty()) {
                    for (const auto& pk : sp.passivePerks) {
                        bool has = false;
                        for (const auto& existing : dp.passivePerks) {
                            if (EqualsIgnoreCase(existing, pk)) {
                                has = true;
                                break;
                            }
                        }
                        if (!has) dp.passivePerks.push_back(pk);
                    }
                }
                if (!sp.activePerks.empty()) {
                    for (const auto& ak : sp.activePerks) {
                        bool has = false;
                        for (const auto& existing : dp.activePerks) {
                            if (EqualsIgnoreCase(existing, ak)) {
                                has = true;
                                break;
                            }
                        }
                        if (!has) dp.activePerks.push_back(ak);
                    }
                }
                break;
            }
        }
        if (!matched) {
            FleetPilotProfile added = sp;
            if (!IsValidXmlHullName(added.shipHull)) {
                if (added.isMothershipPilot) {
                    added.shipHull = "mothership";
                } else {
                    added.shipHull.clear();
                    added.docked = true;
                }
            }
            dst.pilots.push_back(std::move(added));
        }
    }

    dst.revision = std::max(dst.revision, src.revision) + 1;
}

void MergeSurvivingPilotsOnly(FleetProfile& dst, const FleetProfile& src) {
    for (const auto& sp : src.pilots) {
        if (sp.pilotId.empty()) continue;
        for (auto& dp : dst.pilots) {
            if (!EqualsIgnoreCase(dp.pilotId, sp.pilotId)) continue;
            if (dp.dead) break;
            dp.docked = sp.docked;
            dp.isMothershipPilot = sp.isMothershipPilot || dp.isMothershipPilot;
            if (sp.experience > dp.experience) {
                dp.experience = sp.experience;
            }
            for (const auto& pk : sp.passivePerks) {
                bool has = false;
                for (const auto& existing : dp.passivePerks) {
                    if (EqualsIgnoreCase(existing, pk)) { has = true; break; }
                }
                if (!has) dp.passivePerks.push_back(pk);
            }
            for (const auto& ak : sp.activePerks) {
                bool has = false;
                for (const auto& existing : dp.activePerks) {
                    if (EqualsIgnoreCase(existing, ak)) { has = true; break; }
                }
                if (!has) dp.activePerks.push_back(ak);
            }
            break;
        }
    }
}

bool TryFindModuleCatalogCost(const ModuleSpec* table, size_t count, const std::string& xmlName, int64_t& outCost) {
    for (size_t i = 0; i < count; ++i) {
        if (table[i].xmlName && EqualsIgnoreCase(table[i].xmlName, xmlName)) {
            outCost = static_cast<int64_t>(table[i].cost);
            return true;
        }
    }
    return false;
}

int64_t LookupModuleCostForRebuild(const std::string& xmlName) {
    if (xmlName.empty()) return 0;
    auto scan = [&](const ModuleSpec* (*getter)(size_t&), int64_t& outCost) -> bool {
        size_t count = 0;
        const ModuleSpec* table = getter(count);
        return TryFindModuleCatalogCost(table, count, xmlName, outCost);
    };
    int64_t cost = 0;
    if (scan(&GetTurretCatalog, cost)) return cost;
    if (scan(&GetBaseSystemCatalog, cost)) return cost;
    if (scan(&GetBigGunCatalog, cost)) return cost;
    if (scan(&GetSmallGunCatalog, cost)) return cost;
    if (scan(&GetRocketCatalog, cost)) return cost;
    if (scan(&GetFighterSystemCatalog, cost)) return cost;
    return 10000;
}

} // namespace

int32_t ComputeMothershipRebuildCost(const FleetProfile& fleet) {
    constexpr int64_t kBaseMothershipCost = 100000;
    int64_t modulesCost = 0;
    for (const auto& mod : fleet.mothershipModules) {
        modulesCost += LookupModuleCostForRebuild(mod);
    }
    const int64_t total = (kBaseMothershipCost * 22) / 100 + (modulesCost * 15) / 100;
    return static_cast<int32_t>(std::max<int64_t>(0, total));
}

CoopCampaignSave CreateStarterCampaignSave(const std::string& campaignId,
                                           const std::string& p1Name,
                                           const std::string& p2Name) {
    CoopCampaignSave save;
    save.schemaVersion = kCoopCampaignSaveSchemaVersion;
    save.revision = 1;
    save.lastSyncedRevision = 0;
    save.campaignId = campaignId.empty() ? "coop_mvp_01" : campaignId;
    save.player1Name = p1Name.empty() ? "Player1" : p1Name;
    save.player2Name = p2Name.empty() ? "Player2" : p2Name;
    save.pairKey = BuildCanonicalPairKey(save.player1Name, save.player2Name);

    // Player 1 starter fleet
    save.player1Fleet.schemaVersion = 1;
    save.player1Fleet.revision = 1;
    save.player1Fleet.credits = 5000;
    save.player1Fleet.mothershipHull = "mothership";
    save.player1Fleet.mothershipModules = { "Turret_BG1", "Turret_BG1", "Turret_BG1", "Turret_BG1" };
    {
        FleetPilotProfile hero;
        hero.pilotId = "Hero";
        hero.shipHull = "mothership";
        hero.isMothershipPilot = true;
        save.player1Fleet.pilots.push_back(std::move(hero));

        FleetPilotProfile ace;
        ace.pilotId = "Ace";
        ace.shipHull = "excalibur_pl0";
        save.player1Fleet.pilots.push_back(std::move(ace));

        FleetPilotProfile corsair;
        corsair.pilotId = "Corsair";
        corsair.shipHull = "stormcrow_pl0";
        save.player1Fleet.pilots.push_back(std::move(corsair));
    }

    // Player 2 starter fleet
    save.player2Fleet.schemaVersion = 1;
    save.player2Fleet.revision = 1;
    save.player2Fleet.credits = 5000;
    save.player2Fleet.mothershipHull = "mothership";
    save.player2Fleet.mothershipModules = { "Turret_BG1", "Turret_BG1", "Turret_BG1", "Turret_BG1" };
    {
        FleetPilotProfile bp;
        bp.pilotId = "BasePilot";
        bp.shipHull = "mothership";
        bp.isMothershipPilot = true;
        save.player2Fleet.pilots.push_back(std::move(bp));

        FleetPilotProfile viper;
        viper.pilotId = "Viper";
        viper.shipHull = "excalibur_pl0";
        save.player2Fleet.pilots.push_back(std::move(viper));

        FleetPilotProfile phantom;
        phantom.pilotId = "Phantom";
        phantom.shipHull = "stormcrow_pl0";
        save.player2Fleet.pilots.push_back(std::move(phantom));
    }

    save.mercenaryPool = CreateDefaultMercenaryPool();
    save.loanLedger = LoanLedger{};
    save.mailInbox = MailInboxState{};
    save.pendingLootTable = LootTableState{};

    return save;
}

std::string SerializeCoopCampaignSave(const CoopCampaignSave& save) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    oss << "[Campaign]\n";
    oss << "schema=" << save.schemaVersion << "\n";
    oss << "revision=" << save.revision << "\n";
    oss << "last_synced_revision=" << save.lastSyncedRevision << "\n";
    oss << "campaign_id=" << SanitizeValue(save.campaignId) << "\n";
    oss << "pair_key=" << SanitizeValue(save.pairKey) << "\n";
    oss << "player1_name=" << SanitizeValue(save.player1Name) << "\n";
    oss << "player2_name=" << SanitizeValue(save.player2Name) << "\n";
    oss << "active_contract=" << SanitizeValue(save.activeContractId) << "\n";
    oss << "completed=" << JoinCsv(save.completedContracts) << "\n";
    oss << "shared_credits=" << save.sharedCreditsPool << "\n";
    oss << "player1_debt=" << save.player1Debt << "\n";
    oss << "player2_debt=" << save.player2Debt << "\n";
    oss << "next_loot_first_pick=" << static_cast<uint32_t>(save.nextLootFirstPick == 2u ? 2u : 1u) << "\n\n";

    oss << kBeginFleet1 << "\n";
    oss << SerializeFleetProfile(save.player1Fleet);
    oss << kEndFleet1 << "\n\n";

    oss << kBeginFleet2 << "\n";
    oss << SerializeFleetProfile(save.player2Fleet);
    oss << kEndFleet2 << "\n";

    AppendBlock(oss, kBeginMercPool, SerializeMercenaryPool(save.mercenaryPool), kEndMercPool);
    AppendBlock(oss, kBeginLoans, SerializeLoanLedger(save.loanLedger), kEndLoans);
    AppendBlock(oss, kBeginMail, SerializeContractMailState(save.mailInbox), kEndMail);
    AppendBlock(oss, kBeginLoot, SerializeLootTable(save.pendingLootTable), kEndLoot);

    return oss.str();
}

bool DeserializeCoopCampaignSave(const std::string& text, CoopCampaignSave& outSave) {
    if (text.empty()) return false;

    const size_t hdrPos = text.find("[Campaign]");
    if (hdrPos == std::string::npos) return false;
    const size_t fleet1Pos = text.find(kBeginFleet1, hdrPos);
    if (fleet1Pos == std::string::npos) return false;

    CoopCampaignSave tmp;
    const std::string headerText = text.substr(hdrPos, fleet1Pos - hdrPos);
    std::istringstream iss(headerText);
    std::string line;
    bool inCampaign = false;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') continue;
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            inCampaign = (trimmed == "[Campaign]");
            continue;
        }
        if (!inCampaign) continue;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = Trim(trimmed.substr(0, eq));
        const std::string val = Trim(trimmed.substr(eq + 1));

        if (key == "schema") { if (!ParseUint32(val, tmp.schemaVersion)) return false; }
        else if (key == "revision") { if (!ParseUint32(val, tmp.revision)) return false; }
        else if (key == "last_synced_revision") { if (!ParseUint32(val, tmp.lastSyncedRevision)) return false; }
        else if (key == "campaign_id") tmp.campaignId = val;
        else if (key == "pair_key") tmp.pairKey = val;
        else if (key == "player1_name") tmp.player1Name = val;
        else if (key == "player2_name") tmp.player2Name = val;
        else if (key == "active_contract") tmp.activeContractId = val;
        else if (key == "completed") tmp.completedContracts = SplitCsv(val);
        else if (key == "shared_credits") { if (!ParseInt32(val, tmp.sharedCreditsPool)) return false; }
        else if (key == "player1_debt") { if (!ParseInt32(val, tmp.player1Debt)) return false; }
        else if (key == "player2_debt") { if (!ParseInt32(val, tmp.player2Debt)) return false; }
        else if (key == "next_loot_first_pick") {
            uint32_t fp = 0;
            if (!ParseUint32(val, fp) || (fp != 1u && fp != 2u)) return false;
            tmp.nextLootFirstPick = static_cast<uint8_t>(fp);
        }
    }

    if (tmp.schemaVersion == 0 || tmp.schemaVersion > kCoopCampaignSaveSchemaVersion || tmp.revision == 0) {
        return false;
    }

    bool found1 = false, found2 = false;
    const std::string fleet1Text = ExtractBlock(text, kBeginFleet1, kEndFleet1, found1);
    const std::string fleet2Text = ExtractBlock(text, kBeginFleet2, kEndFleet2, found2);
    if (!found1 || !found2) return false;

    if (!DeserializeFleetProfile(fleet1Text, tmp.player1Fleet)) return false;
    if (!DeserializeFleetProfile(fleet2Text, tmp.player2Fleet)) return false;

    const bool requireV2Blocks = (tmp.schemaVersion >= 2u);

    if (requireV2Blocks || HasAnyBlockTag(text, kBeginMercPool, kEndMercPool)) {
        bool foundMerc = false;
        const std::string mercText = ExtractBlock(text, kBeginMercPool, kEndMercPool, foundMerc);
        if (!foundMerc || !DeserializeMercenaryPool(mercText, tmp.mercenaryPool)) return false;
    } else {
        tmp.mercenaryPool = CreateDefaultMercenaryPool();
    }

    if (requireV2Blocks || HasAnyBlockTag(text, kBeginLoans, kEndLoans)) {
        bool foundLoans = false;
        const std::string loansText = ExtractBlock(text, kBeginLoans, kEndLoans, foundLoans);
        if (!foundLoans || !DeserializeLoanLedger(loansText, tmp.loanLedger)) return false;
    } else {
        tmp.loanLedger = LoanLedger{};
    }

    if (requireV2Blocks || HasAnyBlockTag(text, kBeginMail, kEndMail)) {
        bool foundMail = false;
        const std::string mailText = ExtractBlock(text, kBeginMail, kEndMail, foundMail);
        if (!foundMail || !DeserializeContractMailState(mailText, tmp.mailInbox)) return false;
    } else {
        tmp.mailInbox = MailInboxState{};
        for (const auto& cid : tmp.completedContracts) {
            MarkMailCompleted(tmp.mailInbox, cid);
        }
    }

    const bool requireV3Blocks = (tmp.schemaVersion >= 3u);
    if (requireV3Blocks || HasAnyBlockTag(text, kBeginLoot, kEndLoot)) {
        bool foundLoot = false;
        const std::string lootText = ExtractBlock(text, kBeginLoot, kEndLoot, foundLoot);
        if (!foundLoot || !DeserializeLootTable(lootText, tmp.pendingLootTable)) return false;
    } else {
        tmp.pendingLootTable = LootTableState{};
    }

    outSave = std::move(tmp);
    return true;
}

uint64_t ComputeCampaignContentHash(const CoopCampaignSave& save) {
    CoopCampaignSave canonical = save;
    canonical.lastSyncedRevision = 0;
    return Fnv1a64(SerializeCoopCampaignSave(canonical));
}

CampaignSyncDecision ResolveCampaignSaveSync(uint32_t localRev,
                                             uint32_t localLastSynced,
                                             uint64_t localHash,
                                             uint32_t remoteRev,
                                             uint32_t remoteLastSynced,
                                             uint64_t remoteHash) {
    if (localRev == remoteRev) {
        return (localHash == remoteHash)
            ? CampaignSyncDecision::Equal
            : CampaignSyncDecision::ConflictBothChanged;
    }
    if (localRev > remoteRev) {
        if (remoteRev == 0 || remoteRev <= localLastSynced) {
            return CampaignSyncDecision::UseLocalNewer;
        }
        return CampaignSyncDecision::ConflictBothChanged;
    }
    // remoteRev > localRev
    if (localRev == 0 || localRev <= remoteLastSynced) {
        return CampaignSyncDecision::UseRemoteNewer;
    }
    return CampaignSyncDecision::ConflictBothChanged;
}

bool SaveCoopCampaignToFile(const std::wstring& path, const CoopCampaignSave& save) {
    if (path.empty()) return false;
    const std::string data = SerializeCoopCampaignSave(save);
    const std::wstring tmpPath = path + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

bool SaveCoopCampaignIfRevisionMatches(const std::wstring& path,
                                       const CoopCampaignSave& save,
                                       uint32_t expectedDiskRevision) {
    if (path.empty() || save.revision == 0) return false;
    if (expectedDiskRevision > 0 && save.revision < expectedDiskRevision) return false;

    CoopCampaignSave onDisk{};
    const CampaignSaveLoadResult res = LoadCoopCampaignFromFileEx(path, onDisk);
    if (res == CampaignSaveLoadResult::Ok) {
        if (expectedDiskRevision == 0 || onDisk.revision != expectedDiskRevision) {
            return false;
        }
    } else if (res == CampaignSaveLoadResult::NotFound) {
        if (expectedDiskRevision != 0) {
            return false;
        }
    } else {
        return false;
    }

    return SaveCoopCampaignToFile(path, save);
}

CampaignSaveLoadResult LoadCoopCampaignFromFileEx(const std::wstring& path, CoopCampaignSave& outSave) {
    if (path.empty()) return CampaignSaveLoadResult::IoError;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            return CampaignSaveLoadResult::NotFound;
        }
        return CampaignSaveLoadResult::IoError;
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return CampaignSaveLoadResult::IoError;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return CampaignSaveLoadResult::IoError;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (ifs.bad()) return CampaignSaveLoadResult::IoError;
    return DeserializeCoopCampaignSave(oss.str(), outSave)
        ? CampaignSaveLoadResult::Ok
        : CampaignSaveLoadResult::ParseError;
}

bool LoadCoopCampaignFromFile(const std::wstring& path, CoopCampaignSave& outSave) {
    return LoadCoopCampaignFromFileEx(path, outSave) == CampaignSaveLoadResult::Ok;
}

bool HasCompletedContract(const CoopCampaignSave& save, const std::string& contractId) {
    for (const auto& c : save.completedContracts) {
        if (EqualsIgnoreCase(c, contractId)) {
            return true;
        }
    }
    return false;
}

void ApplyContractVictory(CoopCampaignSave& save,
                          const std::string& contractId,
                          int32_t rewardCreditsTotal,
                          const FleetProfile* exportedP1,
                          const FleetProfile* exportedP2,
                          bool isDebtRepayment,
                          LoanResolutionSummary* outLoanResolution,
                          bool collectSalvageToLootTable) {
    const FleetProfile preP1Fleet = save.player1Fleet;
    const FleetProfile preP2Fleet = save.player2Fleet;

    const int32_t half1 = rewardCreditsTotal / 2;
    const int32_t half2 = rewardCreditsTotal - half1;

    if (exportedP1) {
        MergeExportedFleet(save.player1Fleet, *exportedP1, half1);
    } else {
        save.player1Fleet.credits += half1;
    }
    if (exportedP2) {
        MergeExportedFleet(save.player2Fleet, *exportedP2, half2);
    } else {
        save.player2Fleet.credits += half2;
    }

    const LoanResolutionSummary loans = ResolveLoansAfterMission(
        save.loanLedger, save.player1Fleet, save.player2Fleet, false, false);
    if (outLoanResolution) {
        *outLoanResolution = loans;
    }

    if (collectSalvageToLootTable) {
        if (HasPendingCampaignLoot(save)) {
            AutoDistributeRemaining(save.pendingLootTable, save.player1Fleet, save.player2Fleet);
        }
        std::vector<LootEntry> salvage = ExtractMissionSalvageDelta(
            preP1Fleet, save.player1Fleet,
            preP2Fleet, save.player2Fleet,
            &loans);
        if (!salvage.empty()) {
            const uint8_t firstPick = (save.nextLootFirstPick == 2u) ? 2u : 1u;
            InitLootTable(save.pendingLootTable, salvage, firstPick);
            save.nextLootFirstPick = (firstPick == 1u) ? 2u : 1u;
        }
    }

    if (isDebtRepayment) {
        save.player1Debt = 0;
        save.player2Debt = 0;
    }

    if (!contractId.empty()) {
        if (!HasCompletedContract(save, contractId)) {
            save.completedContracts.push_back(contractId);
        }
        MarkMailCompleted(save.mailInbox, contractId);
    }
    save.activeContractId.clear();
    ++save.revision;
}

ContractDefeatSummary ApplyContractDefeat(CoopCampaignSave& save,
                                          const ContractDefeatInput& input,
                                          const FleetProfile* exportedP1,
                                          const FleetProfile* exportedP2) {
    ContractDefeatSummary summary{};

    if (exportedP1) {
        MergeSurvivingPilotsOnly(save.player1Fleet, *exportedP1);
    }
    if (exportedP2) {
        MergeSurvivingPilotsOnly(save.player2Fleet, *exportedP2);
    }

    auto applyBaseLoss = [](FleetProfile& fleet,
                            int32_t& debt,
                            int32_t& outCost,
                            int32_t& outPaid,
                            int32_t& outAddedDebt) {
        fleet.mothershipCargo.clear();
        const int32_t cost = ComputeMothershipRebuildCost(fleet);
        const int32_t avail = std::max(0, fleet.credits);
        const int32_t paid = std::min(avail, cost);
        const int32_t shortfall = cost - paid;
        fleet.credits = avail - paid;
        debt += shortfall;
        outCost = cost;
        outPaid = paid;
        outAddedDebt = shortfall;
    };

    if (input.player1BaseDestroyed) {
        applyBaseLoss(save.player1Fleet, save.player1Debt,
                      summary.player1RebuildCost, summary.player1PaidCredits, summary.player1AddedDebt);
    }
    if (input.player2BaseDestroyed) {
        applyBaseLoss(save.player2Fleet, save.player2Debt,
                      summary.player2RebuildCost, summary.player2PaidCredits, summary.player2AddedDebt);
    }

    for (const auto& pod : input.driftingPods) {
        if (pod.pilotId.empty()) continue;
        FleetProfile& fleet = (pod.ownerTeam == 2u) ? save.player2Fleet : save.player1Fleet;
        bool matched = false;
        for (auto& p : fleet.pilots) {
            if (EqualsIgnoreCase(p.pilotId, pod.pilotId)) {
                matched = true;
                if (!p.dead) {
                    p.dead = true;
                    ++summary.lostPilotsCount;
                }
                MarkMercenaryDead(save.mercenaryPool, p.pilotId);
                break;
            }
        }
        if (!matched) {
            MarkMercenaryDead(save.mercenaryPool, pod.pilotId);
        }
    }

    summary.loanResolution = ResolveLoansAfterMission(
        save.loanLedger,
        save.player1Fleet,
        save.player2Fleet,
        input.player1BaseDestroyed,
        input.player2BaseDestroyed);

    ++save.player1Fleet.revision;
    ++save.player2Fleet.revision;
    save.activeContractId.clear();
    save.lastSyncedRevision = (std::max)(save.lastSyncedRevision, save.revision);
    ++save.revision;
    return summary;
}

bool RecordCampaignPilotPermadeath(const std::wstring& path,
                                   uint8_t ownerTeam,
                                   const std::string& pilotId) {
    if (path.empty() || pilotId.empty()) return false;
    CoopCampaignSave save{};
    if (!LoadCoopCampaignFromFile(path, save)) return false;

    FleetProfile& fleet = (ownerTeam == 2u) ? save.player2Fleet : save.player1Fleet;
    bool changed = false;
    for (auto& p : fleet.pilots) {
        if (EqualsIgnoreCase(p.pilotId, pilotId)) {
            if (!p.dead) {
                p.dead = true;
                changed = true;
            }
            if (MarkMercenaryDead(save.mercenaryPool, p.pilotId)) {
                changed = true;
            }
            break;
        }
    }
    if (!changed) {
        return false;
    }

    ++fleet.revision;
    ++save.revision;
    return SaveCoopCampaignToFile(path, save);
}

bool HireCampaignMercenary(CoopCampaignSave& save,
                           const std::string& mercId,
                           uint8_t playerIndex,
                           const std::string& assignedShipHull) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet || mercId.empty()) return false;
    const MercenaryEntry* merc = FindMercenary(save.mercenaryPool, mercId);
    if (!merc || merc->dead || merc->ownerPlayer != 0) return false;
    if (merc->hireCost < 0 || fleet->credits < merc->hireCost) return false;
    if (!assignedShipHull.empty() &&
        (!IsValidXmlHullName(assignedShipHull) ||
         !HasStorageItem(fleet->portStorage, assignedShipHull, true, 1))) {
        return false;
    }
    for (const auto& p : fleet->pilots) {
        if (!p.dead &&
            (EqualsIgnoreCase(p.pilotId, merc->id) ||
             (!merc->pilotXml.empty() && EqualsIgnoreCase(p.pilotId, merc->pilotXml)))) {
            return false;
        }
    }

    const std::string hireId = merc->id;
    const std::vector<std::string> passive = merc->startingPassivePerks;
    const std::vector<std::string> active = merc->startingActivePerks;
    if (!HireMercenary(save.mercenaryPool, mercId, playerIndex, fleet->credits)) {
        return false;
    }
    if (!assignedShipHull.empty()) {
        ConsumeStorageItem(fleet->portStorage, assignedShipHull, true, 1);
    }

    FleetPilotProfile pilot;
    pilot.pilotId = hireId;
    pilot.shipHull = assignedShipHull;
    pilot.docked = assignedShipHull.empty();
    pilot.passivePerks = passive;
    pilot.activePerks = active;
    fleet->pilots.push_back(std::move(pilot));
    ++fleet->revision;
    ++save.revision;
    return true;
}

const MercenaryEntry* HireCampaignRecruit(CoopCampaignSave& save,
                                          uint8_t playerIndex,
                                          const std::string& assignedShipHull) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet || fleet->credits < kDefaultRecruitHireCost) return nullptr;
    if (!assignedShipHull.empty() &&
        (!IsValidXmlHullName(assignedShipHull) ||
         !HasStorageItem(fleet->portStorage, assignedShipHull, true, 1))) {
        return nullptr;
    }

    const MercenaryEntry* recruit = GenerateRecruit(save.mercenaryPool, playerIndex, fleet->credits);
    if (!recruit) return nullptr;

    EraseDeadPilotById(save.player1Fleet, recruit->id, recruit->pilotXml);
    EraseDeadPilotById(save.player2Fleet, recruit->id, recruit->pilotXml);

    if (!assignedShipHull.empty()) {
        ConsumeStorageItem(fleet->portStorage, assignedShipHull, true, 1);
    }

    FleetPilotProfile pilot;
    pilot.pilotId = recruit->id;
    pilot.shipHull = assignedShipHull;
    pilot.docked = assignedShipHull.empty();
    fleet->pilots.push_back(std::move(pilot));
    ++fleet->revision;
    ++save.revision;
    return recruit;
}

bool ReleaseCampaignMercenary(CoopCampaignSave& save,
                              const std::string& mercId,
                              uint8_t playerIndex) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet || mercId.empty()) return false;
    const MercenaryEntry* merc = FindMercenary(save.mercenaryPool, mercId);
    if (!merc || merc->dead || merc->ownerPlayer != playerIndex) return false;

    for (auto& p : fleet->pilots) {
        if (!p.dead && !p.isMothershipPilot &&
            (EqualsIgnoreCase(p.pilotId, merc->id) ||
             (!merc->pilotXml.empty() && EqualsIgnoreCase(p.pilotId, merc->pilotXml)))) {
            if (!p.shipHull.empty()) {
                AddStorageItem(fleet->portStorage, p.shipHull, true, 1);
                p.shipHull.clear();
            }
            for (const auto& mod : p.mountedModules) {
                if (!mod.empty()) {
                    AddStorageItem(fleet->portStorage, mod, false, 1);
                }
            }
            p.mountedModules.clear();
            break;
        }
    }

    if (!ReleaseMercenaryFromFleet(save.mercenaryPool, mercId, playerIndex, *fleet)) {
        return false;
    }
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool AssignCampaignPilotHull(CoopCampaignSave& save,
                             uint8_t playerIndex,
                             const std::string& pilotId,
                             const std::string& newShipHull) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet || pilotId.empty()) return false;
    if (!newShipHull.empty() && !IsValidXmlHullName(newShipHull)) return false;

    FleetPilotProfile* target = nullptr;
    for (auto& p : fleet->pilots) {
        if (!p.dead && !p.isMothershipPilot && EqualsIgnoreCase(p.pilotId, pilotId)) {
            target = &p;
            break;
        }
    }
    if (!target || EqualsIgnoreCase(target->shipHull, newShipHull)) return false;

    if (!newShipHull.empty() && !HasStorageItem(fleet->portStorage, newShipHull, true, 1)) {
        return false;
    }
    if (!target->shipHull.empty()) {
        AddStorageItem(fleet->portStorage, target->shipHull, true, 1);
    }
    for (const auto& mod : target->mountedModules) {
        if (!mod.empty()) {
            AddStorageItem(fleet->portStorage, mod, false, 1);
        }
    }
    target->mountedModules.clear();
    if (!newShipHull.empty()) {
        ConsumeStorageItem(fleet->portStorage, newShipHull, true, 1);
    }
    target->shipHull = newShipHull;
    target->docked = newShipHull.empty();
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool TransferCampaignItem(CoopCampaignSave& save,
                          uint8_t fromPlayer,
                          uint8_t toPlayer,
                          const std::string& itemName,
                          bool isShip,
                          int32_t count,
                          bool fromPortStorage) {
    if (fromPlayer == toPlayer) return false;
    FleetProfile* fromFleet = GetFleetForPlayer(save, fromPlayer);
    FleetProfile* toFleet = GetFleetForPlayer(save, toPlayer);
    if (!fromFleet || !toFleet) return false;
    if (!TransferItemBetweenPlayers(*fromFleet, *toFleet, itemName, isShip, count, fromPortStorage)) {
        return false;
    }
    int32_t remaining = count;
    for (auto& rec : save.loanLedger.records) {
        if (remaining <= 0) break;
        if (rec.active && rec.ownerPlayer == toPlayer && rec.borrowerPlayer == fromPlayer &&
            rec.isShip == isShip && EqualsIgnoreCase(rec.itemName, itemName)) {
            if (rec.count <= remaining) {
                remaining -= rec.count;
                rec.active = false;
            } else {
                rec.count -= remaining;
                remaining = 0;
            }
        }
    }
    ++fromFleet->revision;
    ++toFleet->revision;
    ++save.revision;
    return true;
}

uint32_t LoanCampaignItem(CoopCampaignSave& save,
                          uint8_t ownerPlayer,
                          uint8_t borrowerPlayer,
                          const std::string& itemName,
                          bool isShip,
                          int32_t count) {
    if (ownerPlayer == borrowerPlayer) return 0;
    FleetProfile* ownerFleet = GetFleetForPlayer(save, ownerPlayer);
    FleetProfile* borrowerFleet = GetFleetForPlayer(save, borrowerPlayer);
    if (!ownerFleet || !borrowerFleet) return 0;
    const uint32_t loanId = LoanItemForNextMission(
        save.loanLedger, ownerPlayer, *ownerFleet, borrowerPlayer, *borrowerFleet, itemName, isShip, count);
    if (loanId == 0) return 0;
    ++ownerFleet->revision;
    ++borrowerFleet->revision;
    ++save.revision;
    return loanId;
}

bool ContributeCampaignSharedFund(CoopCampaignSave& save,
                                  uint8_t playerIndex,
                                  int32_t amount) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet) return false;
    if (!ContributeToSharedFund(*fleet, save.sharedCreditsPool, amount)) return false;
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool WithdrawCampaignSharedFund(CoopCampaignSave& save,
                                uint8_t playerIndex,
                                int32_t amount) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet) return false;
    if (!WithdrawFromSharedFund(*fleet, save.sharedCreditsPool, amount)) return false;
    ++fleet->revision;
    ++save.revision;
    return true;
}

BlackMarketCoopStatus EvaluateCampaignBlackMarket(const CoopCampaignSave& save) {
    return EvaluateCoopBlackMarketStatus(save.mercenaryPool, save.player1Fleet, save.player2Fleet);
}

std::vector<ContractMailEntry> GetCampaignAvailableMails(const CoopCampaignSave& save) {
    const bool hasDebt = (save.player1Debt > 0 || save.player2Debt > 0);
    return GetAvailableMails(save.mailInbox, save.completedContracts, hasDebt);
}

bool MarkCampaignMailRead(CoopCampaignSave& save, const std::string& contractId) {
    if (contractId.empty() || IsMailRead(save.mailInbox, contractId)) return false;
    MarkMailRead(save.mailInbox, contractId);
    ++save.revision;
    return true;
}

bool MarkCampaignMailAccepted(CoopCampaignSave& save, const std::string& contractId) {
    if (contractId.empty() || IsMailAccepted(save.mailInbox, contractId)) return false;
    MarkMailAccepted(save.mailInbox, contractId);
    ++save.revision;
    return true;
}

bool MarkCampaignMailDeclined(CoopCampaignSave& save, const std::string& contractId) {
    if (contractId.empty() || IsMailDeclined(save.mailInbox, contractId)) return false;
    MarkMailDeclined(save.mailInbox, contractId);
    ++save.revision;
    return true;
}

bool HasPendingCampaignLoot(const CoopCampaignSave& save) {
    for (const auto& entry : save.pendingLootTable.entries) {
        if (!entry.claimed && !entry.item.name.empty() && entry.item.count > 0) {
            return true;
        }
    }
    return false;
}

bool ClaimCampaignLootItem(CoopCampaignSave& save, uint32_t entryId, uint8_t playerIndex) {
    FleetProfile* fleet = GetFleetForPlayer(save, playerIndex);
    if (!fleet) return false;
    if (!ClaimLootItem(save.pendingLootTable, entryId, playerIndex, *fleet)) return false;
    ++fleet->revision;
    ++save.revision;
    return true;
}

bool PassCampaignLootTurn(CoopCampaignSave& save, uint8_t playerIndex) {
    if (!HasPendingCampaignLoot(save)) return false;
    if (!PassLootTurn(save.pendingLootTable, playerIndex)) return false;
    ++save.revision;
    return true;
}

uint32_t AutoDistributeCampaignLoot(CoopCampaignSave& save) {
    const uint32_t count = AutoDistributeRemaining(
        save.pendingLootTable, save.player1Fleet, save.player2Fleet);
    if (count > 0) {
        ++save.player1Fleet.revision;
        ++save.player2Fleet.revision;
        ++save.revision;
    }
    return count;
}

bool AreSameCampaignIdentity(const CoopCampaignSave& a, const CoopCampaignSave& b) {
    const std::string idA = Trim(a.campaignId);
    const std::string idB = Trim(b.campaignId);
    const std::string pkA = Trim(a.pairKey);
    const std::string pkB = Trim(b.pairKey);
    if (idA.empty() || idB.empty() || pkA.empty() || pkB.empty()) {
        return false;
    }
    return EqualsIgnoreCase(idA, idB) && EqualsIgnoreCase(pkA, pkB);
}

std::string GenerateUniqueCampaignId(const std::string& p1Name, const std::string& p2Name) {
    static std::atomic<uint32_t> s_seq{0};
    const uint32_t seq = s_seq.fetch_add(1u, std::memory_order_relaxed) + 1u;
    const uint64_t ticks = static_cast<uint64_t>(GetTickCount64());
    const uint64_t pid = static_cast<uint64_t>(GetCurrentProcessId());
    const uint64_t nameHash = Fnv1a64(BuildCanonicalPairKey(p1Name, p2Name));
    const uint64_t mixed = nameHash ^ (ticks << 17) ^ (pid << 33) ^ static_cast<uint64_t>(seq);
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "coop_%016llx", static_cast<unsigned long long>(mixed));
    return std::string(buf);
}

} // namespace swmp
