#include "CoopCampaignSave.h"
#include "HangarCatalog.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <locale>
#include <sstream>

namespace swmp {

namespace {

constexpr const char* kBeginFleet1 = "<<<BEGIN_FLEET_1>>>";
constexpr const char* kEndFleet1   = "<<<END_FLEET_1>>>";
constexpr const char* kBeginFleet2 = "<<<BEGIN_FLEET_2>>>";
constexpr const char* kEndFleet2   = "<<<END_FLEET_2>>>";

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

void MergeExportedFleet(FleetProfile& dst, const FleetProfile& src, int32_t rewardShare) {
    if (IsValidXmlHullName(src.mothershipHull)) {
        dst.mothershipHull = src.mothershipHull;
    }
    if (!src.mothershipModules.empty()) {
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
                added.shipHull = added.isMothershipPilot ? "mothership" : "excalibur_pl0";
            }
            dst.pilots.push_back(std::move(added));
        }
    }

    dst.revision = std::max(dst.revision, src.revision) + 1;
}

void MergeSurvivingPilotsOnly(FleetProfile& dst, const FleetProfile& src) {
    if (IsValidXmlHullName(src.mothershipHull)) {
        dst.mothershipHull = src.mothershipHull;
    }
    if (!src.mothershipModules.empty()) {
        dst.mothershipModules = src.mothershipModules;
    }
    if (src.credits >= 0 && src.credits < dst.credits) {
        dst.credits = src.credits;
    }
    for (const auto& sp : src.pilots) {
        if (sp.pilotId.empty()) continue;
        for (auto& dp : dst.pilots) {
            if (!EqualsIgnoreCase(dp.pilotId, sp.pilotId)) continue;
            if (dp.dead) break;
            dp.docked = sp.docked;
            dp.isMothershipPilot = sp.isMothershipPilot || dp.isMothershipPilot;
            if (IsValidXmlHullName(sp.shipHull)) {
                dp.shipHull = sp.shipHull;
            }
            if (sp.experience > dp.experience) {
                dp.experience = sp.experience;
            }
            dp.mountedModules = sp.mountedModules;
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
    size_t n = 0;
    int64_t cost = 0;
    if (TryFindModuleCatalogCost(GetTurretCatalog(n), n, xmlName, cost)) return cost;
    if (TryFindModuleCatalogCost(GetBaseSystemCatalog(n), n, xmlName, cost)) return cost;
    if (TryFindModuleCatalogCost(GetBigGunCatalog(n), n, xmlName, cost)) return cost;
    if (TryFindModuleCatalogCost(GetSmallGunCatalog(n), n, xmlName, cost)) return cost;
    if (TryFindModuleCatalogCost(GetRocketCatalog(n), n, xmlName, cost)) return cost;
    if (TryFindModuleCatalogCost(GetFighterSystemCatalog(n), n, xmlName, cost)) return cost;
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
    save.schemaVersion = 1;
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
    oss << "player2_debt=" << save.player2Debt << "\n\n";

    oss << kBeginFleet1 << "\n";
    oss << SerializeFleetProfile(save.player1Fleet);
    oss << kEndFleet1 << "\n\n";

    oss << kBeginFleet2 << "\n";
    oss << SerializeFleetProfile(save.player2Fleet);
    oss << kEndFleet2 << "\n";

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
    }

    if (tmp.schemaVersion == 0 || tmp.revision == 0) return false;

    bool found1 = false, found2 = false;
    const std::string fleet1Text = ExtractBlock(text, kBeginFleet1, kEndFleet1, found1);
    const std::string fleet2Text = ExtractBlock(text, kBeginFleet2, kEndFleet2, found2);
    if (!found1 || !found2) return false;

    if (!DeserializeFleetProfile(fleet1Text, tmp.player1Fleet)) return false;
    if (!DeserializeFleetProfile(fleet2Text, tmp.player2Fleet)) return false;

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

bool LoadCoopCampaignFromFile(const std::wstring& path, CoopCampaignSave& outSave) {
    if (path.empty()) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return DeserializeCoopCampaignSave(oss.str(), outSave);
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
                          bool isDebtRepayment) {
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

    if (isDebtRepayment) {
        save.player1Debt = 0;
        save.player2Debt = 0;
    }

    if (!contractId.empty() && !HasCompletedContract(save, contractId)) {
        save.completedContracts.push_back(contractId);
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
        for (auto& p : fleet.pilots) {
            if (EqualsIgnoreCase(p.pilotId, pod.pilotId)) {
                if (!p.dead) {
                    p.dead = true;
                    ++summary.lostPilotsCount;
                }
                break;
            }
        }
    }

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

} // namespace swmp
