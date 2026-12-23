#include "MercenaryPool.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_set>

namespace swmp {

namespace {

struct NamedMercSpec {
    const char* id;
    const char* callsign;
    const char* pilotXml;
    const char* portraitTemplate;
    const char* role;
    const char* personalityTag;
    const char* passivePerks;
    const char* activePerks;
    int32_t hireCost;
    bool hasBlackMarketContacts;
};

constexpr NamedMercSpec kNamedMercSpecs[kNamedMercenaryCount] = {
    { "merc_kestrel", "Kestrel", "Ace", "ace", "Marksman", "Pragmatic",
      "Piloting_1,Gunnery_1", "snipeOut_1", 4800, false },
    { "merc_vesper", "Vesper", "Corsair", "corsair", "Smuggler / Missiles", "Opportunist",
      "Piloting_1,Missiles_Rockets,Black_Market", "missile_salvo_1", 6500, true },
    { "merc_ironclad", "Ironclad", "PatrolOfficer", "patrol", "Escort / Tank", "Stoic",
      "Piloting_1,Gunnery_1,Shields_Op", "burst_1", 5200, false },
    { "merc_cipher", "Cipher", "Phantom", "phantom", "Electronic Warfare", "Cold",
      "Systems_1,Systems_2", "polarization_1", 5800, false },
    { "merc_wren", "Wren", "Astra", "astra", "Field Engineer", "Resourceful",
      "Systems_1,Repairman", "lucky_1", 4200, false },
    { "merc_jackal", "Jackal", "PirateTough", "pirate", "Raider / Fixer", "Greedy",
      "Piloting_1,Gunnery_1,Black_Market", "weak_spot_1", 5400, true },
    { "merc_sable", "Sable", "InocoOperative", "Inoco", "Strike Interceptor", "Professional",
      "Piloting_1,Piloting_2,Countermeasures", "finesse_1", 7600, false },
    { "merc_rook", "Rook", "NAVYOfficer", "navi", "Wing Tactician", "Disciplined",
      "Tactics,Gunnery_1,R_Wingman", "inspire_1", 7200, false },
    { "merc_marlowe", "Marlowe", "TraderGuard", "trade", "Quartermaster / Broker", "Shrewd",
      "Systems_1,F_of_Merchant,Black_Market", "depolarization_1", 4600, true },
    { "merc_pyre", "Pyre", "TriadaThug", "Triada", "Heavy Missile Gunner", "Reckless",
      "Missiles_Rockets,Missiles_2,Rockets_1", "missile_salvo_1", 6400, false },
    { "merc_stray", "Stray", "Heretic", "heretic", "Lone Scout", "Cynical",
      "Piloting_1,Engine_Op,Lone_Wolf", "boost_1", 4000, false },
    { "merc_halcyon", "Halcyon", "USSOperative", "uss", "Covert Recon", "Quiet",
      "Piloting_1,Systems_1,Countermeasures", "jinxed_1", 6900, false },
    { "merc_vanguard", "Vanguard", "PatrolAce", "patrol", "Fleet Interceptor", "Idealistic",
      "Piloting_1,Piloting_2,Gunnery_1,Tactics", "snake_attack_1", 9800, false },
    { "merc_kuro", "Kuro", "TriadaYakuza", "Triada", "Syndicate Enforcer", "Ruthless",
      "Piloting_1,Gunnery_1,Gunnery_2,Criticals_1", "cdg_1", 8800, false },
    { "merc_cobalt", "Cobalt", "InocoAgent", "Inoco", "Systems Specialist", "Analytical",
      "Systems_1,Systems_2,Shields_Op", "hack_ship_1", 10500, false },
    { "merc_corsa", "Corsa", "PirateCaptain", "pirate", "Veteran Smuggler", "Bold",
      "Piloting_1,Gunnery_1,Missiles_Rockets,Black_Market", "burst_1", 9400, true },
    { "merc_talon", "Talon", "Viper", "viper", "Elite Dogfighter", "Arrogant",
      "Piloting_1,Piloting_2,Gunnery_1,Engine_Op", "boost_1", 12400, false },
    { "merc_orion", "Orion", "NAVYAce", "navi", "Squadron Leader", "Measured",
      "Piloting_1,Piloting_2,Gunnery_1,Tactics,Instructor", "inspire_1", 14200, false },
};

struct RecruitTemplate {
    const char* pilotXml;
    const char* portraitTemplate;
};

constexpr RecruitTemplate kRecruitTemplates[] = {
    { "Raymond", "Mercenary" },
    { "PirateRookie", "pirate" },
    { "Trader", "trade" },
    { "PatrolPilot", "patrol" },
};

constexpr const char* kRecruitPrefixes[] = {
    "Alder", "Bram", "Cinder", "Dusk", "Echo", "Flint", "Grim", "Haze",
    "Ion", "Jett", "Kite", "Lark", "Mire", "Nova", "Opal", "Pike",
};

constexpr const char* kRecruitSuffixes[] = {
    "Two", "Seven", "Nine", "Alpha", "Drift", "Edge", "Fury", "Hawk",
    "Line", "Moth", "Null", "Pulse", "Rift", "Spark", "Vale", "Wing",
};

constexpr const char* kRecruitPersonalities[] = {
    "Cautious", "Eager", "Quiet", "Blunt", "Scrappy", "Steady", "Twitchy", "Dry",
};

bool IsValidPlayerIndex(uint8_t playerIndex) {
    return playerIndex == 1 || playerIndex == 2;
}

uint64_t NextSplitMix64(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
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

std::string EscapeValue(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            case ',':  out += "\\,"; break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

bool UnescapeValue(const std::string& s, std::string& out) {
    out.clear();
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\') {
            if (i + 1 >= s.size()) return false;
            ++i;
            switch (s[i]) {
                case '\\': out.push_back('\\'); break;
                case 'r':  out.push_back('\r'); break;
                case 'n':  out.push_back('\n'); break;
                case ',':  out.push_back(','); break;
                default:   return false;
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return true;
}

std::string JoinEscapedCsv(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += EscapeValue(items[i]);
    }
    return out;
}

bool SplitEscapedCsv(const std::string& s, std::vector<std::string>& outItems) {
    outItems.clear();
    if (s.empty()) return true;

    std::string cur;
    for (size_t i = 0; i < s.size(); ++i) {
        const char ch = s[i];
        if (ch == '\\') {
            if (i + 1 >= s.size()) return false;
            ++i;
            switch (s[i]) {
                case '\\': cur.push_back('\\'); break;
                case 'r':  cur.push_back('\r'); break;
                case 'n':  cur.push_back('\n'); break;
                case ',':  cur.push_back(','); break;
                default:   return false;
            }
        } else if (ch == ',') {
            if (cur.empty()) return false;
            outItems.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    if (cur.empty()) return false;
    outItems.push_back(std::move(cur));
    return true;
}

std::vector<std::string> SplitStaticCsv(const char* csv) {
    std::vector<std::string> out;
    if (!csv || !*csv) return out;
    std::string s(csv);
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t comma = s.find(',', pos);
        const std::string tok = comma == std::string::npos ? s.substr(pos) : s.substr(pos, comma - pos);
        if (!tok.empty()) out.push_back(tok);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

bool ContainsPerk(const std::vector<std::string>& perks, const char* perkId) {
    for (const auto& p : perks) {
        if (p == perkId) return true;
    }
    return false;
}

template <typename T>
bool ParseUnsignedStrict(const std::string& s, T& outVal) {
    if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return false;
    T val = 0;
    const char* begin = s.data();
    const char* end = begin + s.size();
    const auto res = std::from_chars(begin, end, val, 10);
    if (res.ec != std::errc{} || res.ptr != end) return false;
    outVal = val;
    return true;
}

bool ParseInt32Strict(const std::string& s, int32_t& outVal) {
    if (s.empty()) return false;
    if (s[0] == '-') {
        if (s.size() < 2 || !std::isdigit(static_cast<unsigned char>(s[1]))) return false;
    } else if (!std::isdigit(static_cast<unsigned char>(s[0]))) {
        return false;
    }
    int32_t val = 0;
    const char* begin = s.data();
    const char* end = begin + s.size();
    const auto res = std::from_chars(begin, end, val, 10);
    if (res.ec != std::errc{} || res.ptr != end) return false;
    outVal = val;
    return true;
}

bool ParseBoolStrict(const std::string& s, bool& outVal) {
    if (s == "1" || s == "true") {
        outVal = true;
        return true;
    }
    if (s == "0" || s == "false") {
        outVal = false;
        return true;
    }
    return false;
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

std::string FormatRecruitXmlId(uint32_t slotIndex) {
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "MP_Recruit_%02u", static_cast<unsigned>(slotIndex));
    return buf;
}

bool ParseRecruitSequence(const std::string& id, uint32_t& outSeq) {
    constexpr const char* kLegacyPrefix = "recruit_";
    constexpr size_t kLegacyPrefixLen = 8;
    if (id.rfind(kLegacyPrefix, 0) == 0 && id.size() > kLegacyPrefixLen) {
        return ParseUnsignedStrict<uint32_t>(id.substr(kLegacyPrefixLen), outSeq);
    }
    constexpr const char* kXmlPrefix = "MP_Recruit_";
    constexpr size_t kXmlPrefixLen = 11;
    if (id.rfind(kXmlPrefix, 0) == 0 && id.size() > kXmlPrefixLen) {
        return ParseUnsignedStrict<uint32_t>(id.substr(kXmlPrefixLen), outSeq);
    }
    return false;
}

const FleetPilotProfile* FindFleetPilot(const FleetProfile& fleet, const std::string& pilotId) {
    for (const auto& p : fleet.pilots) {
        if (EqualsIgnoreCase(p.pilotId, pilotId)) return &p;
    }
    return nullptr;
}

const FleetPilotProfile* FindFleetPilotForMerc(const FleetProfile& fleet, const MercenaryEntry& merc) {
    if (const FleetPilotProfile* byId = FindFleetPilot(fleet, merc.id)) {
        return byId;
    }
    if (!merc.pilotXml.empty() && !EqualsIgnoreCase(merc.pilotXml, merc.id)) {
        return FindFleetPilot(fleet, merc.pilotXml);
    }
    return nullptr;
}

const MercenaryEntry* FindMercenaryByAnyId(const MercenaryPoolState& state, const std::string& pilotId) {
    for (const auto& m : state.mercenaries) {
        if (EqualsIgnoreCase(m.id, pilotId) ||
            (!m.pilotXml.empty() && EqualsIgnoreCase(m.pilotXml, pilotId))) {
            return &m;
        }
    }
    return nullptr;
}

struct ParsedMercFlags {
    bool hasId = false;
    bool hasCallsign = false;
    bool hasPilotXml = false;
    bool hasPortrait = false;
    bool hasRole = false;
    bool hasPersonality = false;
    bool hasPassivePerks = false;
    bool hasActivePerks = false;
    bool hasHireCost = false;
    bool hasBlackMarket = false;
    bool hasOwner = false;
    bool hasDead = false;
    bool hasProcedural = false;

    bool AllPresent() const {
        return hasId && hasCallsign && hasPilotXml && hasPortrait && hasRole &&
               hasPersonality && hasPassivePerks && hasActivePerks && hasHireCost &&
               hasBlackMarket && hasOwner && hasDead && hasProcedural;
    }
};

} // namespace

MercenaryPoolState CreateDefaultMercenaryPool(uint64_t seed) {
    MercenaryPoolState state;
    state.schemaVersion = kMercenaryPoolSchemaVersion;
    state.rngState = seed;
    state.nextRecruitSeq = 1;
    state.mercenaries.reserve(kNamedMercenaryCount);

    for (const auto& spec : kNamedMercSpecs) {
        MercenaryEntry entry;
        entry.id = spec.id;
        entry.callsign = spec.callsign;
        entry.pilotXml = spec.id;
        entry.portraitTemplate = spec.portraitTemplate;
        entry.role = spec.role;
        entry.personalityTag = spec.personalityTag;
        entry.startingPassivePerks = SplitStaticCsv(spec.passivePerks);
        entry.startingActivePerks = SplitStaticCsv(spec.activePerks);
        entry.hireCost = spec.hireCost;
        entry.hasBlackMarketContacts = spec.hasBlackMarketContacts;
        entry.ownerPlayer = 0;
        entry.dead = false;
        entry.isProcedural = false;
        state.mercenaries.push_back(std::move(entry));
    }

    return state;
}

const MercenaryEntry* FindMercenary(const MercenaryPoolState& state, const std::string& mercId) {
    for (const auto& m : state.mercenaries) {
        if (m.id == mercId) return &m;
    }
    return nullptr;
}

MercenaryEntry* FindMercenary(MercenaryPoolState& state, const std::string& mercId) {
    for (auto& m : state.mercenaries) {
        if (m.id == mercId) return &m;
    }
    return nullptr;
}

bool HireMercenary(MercenaryPoolState& state,
                   const std::string& mercId,
                   uint8_t playerIndex,
                   int32_t& inOutCredits) {
    if (!IsValidPlayerIndex(playerIndex)) return false;
    MercenaryEntry* merc = FindMercenary(state, mercId);
    if (!merc || merc->dead || merc->ownerPlayer != 0) return false;
    if (merc->hireCost < 0 || inOutCredits < merc->hireCost) return false;

    inOutCredits -= merc->hireCost;
    merc->ownerPlayer = playerIndex;
    return true;
}

bool ReleaseMercenary(MercenaryPoolState& state,
                      const std::string& mercId,
                      uint8_t playerIndex) {
    if (!IsValidPlayerIndex(playerIndex)) return false;
    MercenaryEntry* merc = FindMercenary(state, mercId);
    if (!merc || merc->dead || merc->ownerPlayer != playerIndex) return false;

    merc->ownerPlayer = 0;
    return true;
}

bool ReleaseMercenaryFromFleet(MercenaryPoolState& state,
                               const std::string& mercId,
                               uint8_t playerIndex,
                               FleetProfile& fleet) {
    const MercenaryEntry* merc = FindMercenary(state, mercId);
    if (!merc || merc->dead || merc->ownerPlayer != playerIndex) return false;
    const std::string matchId = merc->id;
    const std::string matchXml = merc->pilotXml;
    if (!ReleaseMercenary(state, mercId, playerIndex)) return false;

    fleet.pilots.erase(
        std::remove_if(fleet.pilots.begin(), fleet.pilots.end(),
                       [&](const FleetPilotProfile& p) {
                           return EqualsIgnoreCase(p.pilotId, matchId) ||
                                  (!matchXml.empty() && EqualsIgnoreCase(p.pilotId, matchXml));
                       }),
        fleet.pilots.end());
    return true;
}

bool MarkMercenaryDead(MercenaryPoolState& state, const std::string& mercId) {
    MercenaryEntry* merc = FindMercenary(state, mercId);
    if (!merc) {
        for (auto& m : state.mercenaries) {
            if (EqualsIgnoreCase(m.id, mercId) ||
                (!m.pilotXml.empty() && EqualsIgnoreCase(m.pilotXml, mercId))) {
                merc = &m;
                break;
            }
        }
    }
    if (!merc) return false;
    merc->dead = true;
    return true;
}

size_t PruneDeadRecruits(MercenaryPoolState& state,
                         FleetProfile* p1Fleet,
                         FleetProfile* p2Fleet) {
    auto hasLivingInFleet = [](const FleetProfile* fleet, const MercenaryEntry& m) -> bool {
        if (!fleet) return false;
        for (const auto& p : fleet->pilots) {
            if (p.dead) continue;
            if (EqualsIgnoreCase(p.pilotId, m.id) ||
                (!m.pilotXml.empty() && EqualsIgnoreCase(p.pilotId, m.pilotXml))) {
                return true;
            }
        }
        return false;
    };
    auto eraseDeadFromFleet = [](FleetProfile* fleet, const std::string& id, const std::string& xml) {
        if (!fleet) return;
        fleet->pilots.erase(
            std::remove_if(fleet->pilots.begin(), fleet->pilots.end(),
                           [&](const FleetPilotProfile& p) {
                               return p.dead &&
                                      (EqualsIgnoreCase(p.pilotId, id) ||
                                       (!xml.empty() && EqualsIgnoreCase(p.pilotId, xml)));
                           }),
            fleet->pilots.end());
    };

    size_t pruned = 0;
    for (auto it = state.mercenaries.begin(); it != state.mercenaries.end(); ) {
        if (it->isProcedural && it->dead &&
            !hasLivingInFleet(p1Fleet, *it) && !hasLivingInFleet(p2Fleet, *it)) {
            eraseDeadFromFleet(p1Fleet, it->id, it->pilotXml);
            eraseDeadFromFleet(p2Fleet, it->id, it->pilotXml);
            it = state.mercenaries.erase(it);
            ++pruned;
        } else {
            ++it;
        }
    }
    return pruned;
}

const MercenaryEntry* GenerateRecruit(MercenaryPoolState& state,
                                      uint8_t playerIndex,
                                      int32_t& inOutCredits) {
    if (!IsValidPlayerIndex(playerIndex)) return nullptr;
    if (inOutCredits < kDefaultRecruitHireCost) return nullptr;
    if (state.nextRecruitSeq == 0 || state.nextRecruitSeq == std::numeric_limits<uint32_t>::max()) {
        return nullptr;
    }

    std::string id;
    size_t recycleIdx = state.mercenaries.size();
    for (uint32_t slot = 1; slot <= static_cast<uint32_t>(kMaxRecruitPoolSize); ++slot) {
        const std::string candidate = FormatRecruitXmlId(slot);
        if (FindMercenaryByAnyId(state, candidate) == nullptr) {
            id = candidate;
            break;
        }
    }
    if (id.empty()) {
        for (uint32_t slot = 1; slot <= static_cast<uint32_t>(kMaxRecruitPoolSize); ++slot) {
            const std::string candidate = FormatRecruitXmlId(slot);
            for (size_t i = 0; i < state.mercenaries.size(); ++i) {
                const auto& m = state.mercenaries[i];
                if (m.isProcedural && m.dead &&
                    (EqualsIgnoreCase(m.id, candidate) ||
                     (!m.pilotXml.empty() && EqualsIgnoreCase(m.pilotXml, candidate)))) {
                    id = candidate;
                    recycleIdx = i;
                    break;
                }
            }
            if (!id.empty()) break;
        }
    }
    if (id.empty()) return nullptr;

    constexpr size_t kTemplateCount = sizeof(kRecruitTemplates) / sizeof(kRecruitTemplates[0]);
    constexpr size_t kPrefixCount = sizeof(kRecruitPrefixes) / sizeof(kRecruitPrefixes[0]);
    constexpr size_t kSuffixCount = sizeof(kRecruitSuffixes) / sizeof(kRecruitSuffixes[0]);
    constexpr size_t kPersonalityCount = sizeof(kRecruitPersonalities) / sizeof(kRecruitPersonalities[0]);

    const uint64_t r0 = NextSplitMix64(state.rngState);
    const uint64_t r1 = NextSplitMix64(state.rngState);
    const uint64_t r2 = NextSplitMix64(state.rngState);

    const auto& tmpl = kRecruitTemplates[r0 % kTemplateCount];
    const std::string callsign =
        std::string(kRecruitPrefixes[r1 % kPrefixCount]) + " " +
        kRecruitSuffixes[(r1 >> 16) % kSuffixCount];

    MercenaryEntry entry;
    entry.id = id;
    entry.callsign = callsign;
    entry.pilotXml = id;
    entry.portraitTemplate = tmpl.portraitTemplate;
    entry.role = "Recruit";
    entry.personalityTag = kRecruitPersonalities[r2 % kPersonalityCount];
    entry.hireCost = kDefaultRecruitHireCost;
    entry.hasBlackMarketContacts = false;
    entry.ownerPlayer = playerIndex;
    entry.dead = false;
    entry.isProcedural = true;

    if (recycleIdx < state.mercenaries.size()) {
        state.mercenaries.erase(state.mercenaries.begin() + static_cast<std::ptrdiff_t>(recycleIdx));
    }

    ++state.nextRecruitSeq;
    inOutCredits -= kDefaultRecruitHireCost;
    state.mercenaries.push_back(std::move(entry));
    return &state.mercenaries.back();
}

bool HasBlackMarketAccess(const MercenaryPoolState& state,
                          uint8_t playerIndex,
                          const FleetProfile& fleetProfile) {
    if (!IsValidPlayerIndex(playerIndex)) return false;

    for (const auto& merc : state.mercenaries) {
        if (merc.ownerPlayer != playerIndex || merc.dead) continue;
        const FleetPilotProfile* fleetPilot = FindFleetPilotForMerc(fleetProfile, merc);
        if (fleetPilot && fleetPilot->dead) continue;

        const bool mercHasPerk =
            merc.hasBlackMarketContacts ||
            ContainsPerk(merc.startingPassivePerks, kBlackMarketPerkId) ||
            ContainsPerk(merc.startingActivePerks, kBlackMarketPerkId);
        const bool fleetHasPerk =
            fleetPilot &&
            (ContainsPerk(fleetPilot->passivePerks, kBlackMarketPerkId) ||
             ContainsPerk(fleetPilot->activePerks, kBlackMarketPerkId));
        if (mercHasPerk || fleetHasPerk) return true;
    }

    for (const auto& pilot : fleetProfile.pilots) {
        if (pilot.dead) continue;
        const MercenaryEntry* merc = FindMercenaryByAnyId(state, pilot.pilotId);
        if (merc) {
            continue;
        }
        if (ContainsPerk(pilot.passivePerks, kBlackMarketPerkId) ||
            ContainsPerk(pilot.activePerks, kBlackMarketPerkId)) {
            return true;
        }
    }

    return false;
}

BlackMarketCoopStatus EvaluateCoopBlackMarketStatus(const MercenaryPoolState& state,
                                                    const FleetProfile& p1Fleet,
                                                    const FleetProfile& p2Fleet) {
    BlackMarketCoopStatus status;
    status.p1HasAccess = HasBlackMarketAccess(state, 1, p1Fleet);
    status.p2HasAccess = HasBlackMarketAccess(state, 2, p2Fleet);
    status.p1CanProxyForP2 = status.p1HasAccess && !status.p2HasAccess;
    status.p2CanProxyForP1 = status.p2HasAccess && !status.p1HasAccess;
    status.sharedMarketOpen = status.p1HasAccess || status.p2HasAccess;
    return status;
}

std::string SerializeMercenaryPool(const MercenaryPoolState& state) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    oss << "[MercenaryPool]\n";
    oss << "schema=" << state.schemaVersion << "\n";
    oss << "rng_state=" << state.rngState << "\n";
    oss << "next_recruit_seq=" << state.nextRecruitSeq << "\n\n";

    for (size_t i = 0; i < state.mercenaries.size(); ++i) {
        const auto& m = state.mercenaries[i];
        oss << "[Mercenary." << i << "]\n";
        oss << "id=" << EscapeValue(m.id) << "\n";
        oss << "callsign=" << EscapeValue(m.callsign) << "\n";
        oss << "pilot_xml=" << EscapeValue(m.pilotXml) << "\n";
        oss << "portrait=" << EscapeValue(m.portraitTemplate) << "\n";
        oss << "role=" << EscapeValue(m.role) << "\n";
        oss << "personality=" << EscapeValue(m.personalityTag) << "\n";
        oss << "passive_perks=" << JoinEscapedCsv(m.startingPassivePerks) << "\n";
        oss << "active_perks=" << JoinEscapedCsv(m.startingActivePerks) << "\n";
        oss << "hire_cost=" << m.hireCost << "\n";
        oss << "black_market=" << (m.hasBlackMarketContacts ? 1 : 0) << "\n";
        oss << "owner=" << static_cast<uint32_t>(m.ownerPlayer) << "\n";
        oss << "dead=" << (m.dead ? 1 : 0) << "\n";
        oss << "procedural=" << (m.isProcedural ? 1 : 0) << "\n\n";
    }

    return oss.str();
}

bool DeserializeMercenaryPool(const std::string& text, MercenaryPoolState& outState) {
    MercenaryPoolState parsed{};
    parsed.schemaVersion = 0;
    parsed.rngState = 0;
    parsed.nextRecruitSeq = 0;

    bool sawMeta = false;
    bool hasSchema = false;
    bool hasRngState = false;
    bool hasNextSeq = false;

    std::string section;
    bool inMercSection = false;
    std::vector<ParsedMercFlags> mercFlags;
    std::unordered_set<std::string> seenIds;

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
            section = Trim(trimmed.substr(1, trimmed.size() - 2));
            if (section == "MercenaryPool") {
                if (sawMeta) return false;
                sawMeta = true;
                inMercSection = false;
            } else if (section.rfind("Mercenary.", 0) == 0) {
                uint32_t secIdx = 0;
                if (!ParseUnsignedStrict<uint32_t>(section.substr(10), secIdx)) return false;
                if (secIdx != parsed.mercenaries.size()) return false;
                parsed.mercenaries.emplace_back();
                mercFlags.emplace_back();
                inMercSection = true;
            } else {
                return false;
            }
            continue;
        }

        if (section.empty()) return false;
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = Trim(trimmed.substr(0, eq));
        const std::string rawVal = Trim(trimmed.substr(eq + 1));

        if (!inMercSection) {
            if (key == "schema") {
                if (hasSchema || !ParseUnsignedStrict<uint32_t>(rawVal, parsed.schemaVersion)) return false;
                hasSchema = true;
            } else if (key == "rng_state") {
                if (hasRngState || !ParseUnsignedStrict<uint64_t>(rawVal, parsed.rngState)) return false;
                hasRngState = true;
            } else if (key == "next_recruit_seq") {
                if (hasNextSeq || !ParseUnsignedStrict<uint32_t>(rawVal, parsed.nextRecruitSeq)) return false;
                hasNextSeq = true;
            } else {
                return false;
            }
            continue;
        }

        MercenaryEntry& m = parsed.mercenaries.back();
        ParsedMercFlags& f = mercFlags.back();

        if (key == "id") {
            if (f.hasId || !UnescapeValue(rawVal, m.id) || m.id.empty()) return false;
            f.hasId = true;
        } else if (key == "callsign") {
            if (f.hasCallsign || !UnescapeValue(rawVal, m.callsign) || m.callsign.empty()) return false;
            f.hasCallsign = true;
        } else if (key == "pilot_xml") {
            if (f.hasPilotXml || !UnescapeValue(rawVal, m.pilotXml) || m.pilotXml.empty()) return false;
            f.hasPilotXml = true;
        } else if (key == "portrait") {
            if (f.hasPortrait || !UnescapeValue(rawVal, m.portraitTemplate) || m.portraitTemplate.empty()) return false;
            f.hasPortrait = true;
        } else if (key == "role") {
            if (f.hasRole || !UnescapeValue(rawVal, m.role)) return false;
            f.hasRole = true;
        } else if (key == "personality") {
            if (f.hasPersonality || !UnescapeValue(rawVal, m.personalityTag)) return false;
            f.hasPersonality = true;
        } else if (key == "passive_perks") {
            if (f.hasPassivePerks || !SplitEscapedCsv(rawVal, m.startingPassivePerks)) return false;
            f.hasPassivePerks = true;
        } else if (key == "active_perks") {
            if (f.hasActivePerks || !SplitEscapedCsv(rawVal, m.startingActivePerks)) return false;
            f.hasActivePerks = true;
        } else if (key == "hire_cost") {
            if (f.hasHireCost || !ParseInt32Strict(rawVal, m.hireCost) || m.hireCost < 0) return false;
            f.hasHireCost = true;
        } else if (key == "black_market") {
            if (f.hasBlackMarket || !ParseBoolStrict(rawVal, m.hasBlackMarketContacts)) return false;
            f.hasBlackMarket = true;
        } else if (key == "owner") {
            uint32_t owner = 0;
            if (f.hasOwner || !ParseUnsignedStrict<uint32_t>(rawVal, owner) || owner > 2) return false;
            m.ownerPlayer = static_cast<uint8_t>(owner);
            f.hasOwner = true;
        } else if (key == "dead") {
            if (f.hasDead || !ParseBoolStrict(rawVal, m.dead)) return false;
            f.hasDead = true;
        } else if (key == "procedural") {
            if (f.hasProcedural || !ParseBoolStrict(rawVal, m.isProcedural)) return false;
            f.hasProcedural = true;
        } else {
            return false;
        }
    }

    if (!sawMeta || !hasSchema || !hasRngState || !hasNextSeq) return false;
    if (parsed.schemaVersion != kMercenaryPoolSchemaVersion) return false;
    if (parsed.nextRecruitSeq < 1) return false;

    for (size_t i = 0; i < parsed.mercenaries.size(); ++i) {
        if (!mercFlags[i].AllPresent()) return false;
        const auto& m = parsed.mercenaries[i];
        if (!seenIds.insert(m.id).second) return false;
        uint32_t seq = 0;
        if (ParseRecruitSequence(m.id, seq) && seq >= parsed.nextRecruitSeq) return false;
    }

    outState = std::move(parsed);
    return true;
}

} // namespace swmp
