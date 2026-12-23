#pragma once

#include "FleetProfile.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

constexpr uint32_t kMercenaryPoolSchemaVersion = 1;
constexpr size_t kNamedMercenaryCount = 18;
constexpr size_t kMaxRecruitPoolSize = 24;
constexpr const char* kBlackMarketPerkId = "Black_Market";
constexpr int32_t kDefaultRecruitHireCost = 1200;
constexpr uint64_t kDefaultMercenaryPoolSeed = 0x574D50434F4F5031ULL;

/// One named mercenary or procedurally generated recruit in the shared co-op pool.
struct MercenaryEntry {
    std::string id;
    std::string callsign;
    std::string pilotXml;
    std::string portraitTemplate;
    std::string role;
    std::string personalityTag;
    std::vector<std::string> startingPassivePerks;
    std::vector<std::string> startingActivePerks;
    int32_t hireCost = 0;
    bool hasBlackMarketContacts = false;
    uint8_t ownerPlayer = 0;
    bool dead = false;
    bool isProcedural = false;
};

/// Persistent shared mercenary pool state including deterministic PRNG state for recruits.
struct MercenaryPoolState {
    uint32_t schemaVersion = kMercenaryPoolSchemaVersion;
    uint64_t rngState = kDefaultMercenaryPoolSeed;
    uint32_t nextRecruitSeq = 1;
    std::vector<MercenaryEntry> mercenaries;
};

/// Evaluated Black Market access and proxy status for a two-player co-op pair.
struct BlackMarketCoopStatus {
    bool p1HasAccess = false;
    bool p2HasAccess = false;
    bool p1CanProxyForP2 = false;
    bool p2CanProxyForP1 = false;
    bool sharedMarketOpen = false;
};

/// Builds a fresh shared pool containing the 18 unique named mercenaries.
MercenaryPoolState CreateDefaultMercenaryPool(uint64_t seed = kDefaultMercenaryPoolSeed);

/// Finds a mercenary or recruit by ID, or returns nullptr if not found.
const MercenaryEntry* FindMercenary(const MercenaryPoolState& state, const std::string& mercId);

/// Finds a mutable mercenary or recruit by ID, or returns nullptr if not found.
MercenaryEntry* FindMercenary(MercenaryPoolState& state, const std::string& mercId);

/// Hires an available, living mercenary for playerIndex (1 or 2) if credits suffice.
bool HireMercenary(MercenaryPoolState& state,
                   const std::string& mercId,
                   uint8_t playerIndex,
                   int32_t& inOutCredits);

/// Releases a living mercenary back to the shared pool if currently owned by playerIndex.
bool ReleaseMercenary(MercenaryPoolState& state,
                      const std::string& mercId,
                      uint8_t playerIndex);

/// Releases a living mercenary from both the shared pool and the player's FleetProfile.
bool ReleaseMercenaryFromFleet(MercenaryPoolState& state,
                               const std::string& mercId,
                               uint8_t playerIndex,
                               FleetProfile& fleet);

/// Permanently marks a mercenary dead (never revives). Returns false only if not found.
bool MarkMercenaryDead(MercenaryPoolState& state, const std::string& mercId);

size_t PruneDeadRecruits(MercenaryPoolState& state,
                         FleetProfile* p1Fleet = nullptr,
                         FleetProfile* p2Fleet = nullptr);

/// Deterministically generates a cheap zero-perk recruit assigned directly to playerIndex (1 or 2).
/// Returned pointer remains valid until the next mutation to state.mercenaries.
const MercenaryEntry* GenerateRecruit(MercenaryPoolState& state,
                                      uint8_t playerIndex,
                                      int32_t& inOutCredits);

/// Evaluates whether playerIndex (1 or 2) has a living pilot with Black Market contacts.
bool HasBlackMarketAccess(const MercenaryPoolState& state,
                          uint8_t playerIndex,
                          const FleetProfile& fleetProfile);

/// Evaluates Black Market access and proxy purchasing eligibility for both co-op players.
BlackMarketCoopStatus EvaluateCoopBlackMarketStatus(const MercenaryPoolState& state,
                                                    const FleetProfile& p1Fleet,
                                                    const FleetProfile& p2Fleet);

/// Serializes MercenaryPoolState into a versioned, escaped INI-style text document.
std::string SerializeMercenaryPool(const MercenaryPoolState& state);

/// Strictly parses a serialized MercenaryPoolState document. Returns false if invalid.
bool DeserializeMercenaryPool(const std::string& text, MercenaryPoolState& outState);

} // namespace swmp
