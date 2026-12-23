#include "../src/game/MercenaryPool.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <unordered_set>

static void TestDefaultPool() {
    const swmp::MercenaryPoolState pool = swmp::CreateDefaultMercenaryPool();
    assert(pool.schemaVersion == swmp::kMercenaryPoolSchemaVersion);
    assert(pool.nextRecruitSeq == 1);
    assert(pool.mercenaries.size() == swmp::kNamedMercenaryCount);
    assert(pool.mercenaries.size() == 18);

    std::unordered_set<std::string> ids;
    std::unordered_set<std::string> callsigns;
    std::unordered_set<std::string> starterIds = { "Hero", "Ace", "Corsair", "BasePilot", "Viper", "Phantom" };
    size_t blackMarketCount = 0;

    for (const auto& m : pool.mercenaries) {
        assert(!m.id.empty());
        assert(!m.callsign.empty());
        assert(!m.pilotXml.empty());
        assert(m.id == m.pilotXml);
        assert(starterIds.find(m.pilotXml) == starterIds.end());
        assert(!m.portraitTemplate.empty());
        assert(!m.role.empty());
        assert(!m.personalityTag.empty());
        assert(m.hireCost > 0);
        assert(m.ownerPlayer == 0);
        assert(!m.dead);
        assert(!m.isProcedural);
        assert(ids.insert(m.id).second);
        assert(callsigns.insert(m.callsign).second);

        bool hasPerk = false;
        for (const auto& p : m.startingPassivePerks) {
            if (p == swmp::kBlackMarketPerkId) hasPerk = true;
        }
        assert(m.hasBlackMarketContacts == hasPerk);
        if (m.hasBlackMarketContacts) ++blackMarketCount;
    }

    assert(blackMarketCount >= 1);
}

static void TestSharedExclusivityCreditsReleaseAndPermadeath() {
    swmp::MercenaryPoolState pool = swmp::CreateDefaultMercenaryPool();
    int32_t p1Credits = 20000;
    int32_t p2Credits = 20000;

    assert(!swmp::HireMercenary(pool, "merc_nonexistent", 1, p1Credits));
    assert(!swmp::HireMercenary(pool, "merc_kestrel", 0, p1Credits));
    assert(!swmp::HireMercenary(pool, "merc_kestrel", 3, p1Credits));
    assert(p1Credits == 20000);

    int32_t lowCredits = 100;
    assert(!swmp::HireMercenary(pool, "merc_kestrel", 1, lowCredits));
    assert(lowCredits == 100);
    assert(swmp::FindMercenary(pool, "merc_kestrel")->ownerPlayer == 0);

    const int32_t kestrelCost = swmp::FindMercenary(pool, "merc_kestrel")->hireCost;
    assert(swmp::HireMercenary(pool, "merc_kestrel", 1, p1Credits));
    assert(p1Credits == 20000 - kestrelCost);
    assert(swmp::FindMercenary(pool, "merc_kestrel")->ownerPlayer == 1);

    assert(!swmp::HireMercenary(pool, "merc_kestrel", 1, p1Credits));
    assert(!swmp::HireMercenary(pool, "merc_kestrel", 2, p2Credits));
    assert(p2Credits == 20000);

    assert(!swmp::ReleaseMercenary(pool, "merc_kestrel", 2));
    assert(!swmp::ReleaseMercenary(pool, "merc_kestrel", 0));
    assert(swmp::FindMercenary(pool, "merc_kestrel")->ownerPlayer == 1);

    assert(swmp::ReleaseMercenary(pool, "merc_kestrel", 1));
    assert(swmp::FindMercenary(pool, "merc_kestrel")->ownerPlayer == 0);

    assert(swmp::HireMercenary(pool, "merc_kestrel", 2, p2Credits));
    assert(p2Credits == 20000 - kestrelCost);
    assert(swmp::FindMercenary(pool, "merc_kestrel")->ownerPlayer == 2);

    assert(!swmp::MarkMercenaryDead(pool, "merc_nonexistent"));
    assert(swmp::MarkMercenaryDead(pool, "merc_kestrel"));
    assert(swmp::FindMercenary(pool, "merc_kestrel")->dead);
    assert(!swmp::ReleaseMercenary(pool, "merc_kestrel", 2));
    assert(swmp::MarkMercenaryDead(pool, "merc_kestrel"));
    assert(swmp::FindMercenary(pool, "merc_kestrel")->dead);

    assert(swmp::MarkMercenaryDead(pool, "merc_wren"));
    assert(!swmp::HireMercenary(pool, "merc_wren", 1, p1Credits));
    assert(swmp::FindMercenary(pool, "merc_wren")->dead);
    assert(swmp::FindMercenary(pool, "merc_wren")->ownerPlayer == 0);
}

static void TestDeterministicProceduralRecruits() {
    swmp::MercenaryPoolState poolA = swmp::CreateDefaultMercenaryPool(123456789ULL);
    int32_t creditsA = 100000;

    int32_t tooPoor = swmp::kDefaultRecruitHireCost - 1;
    const uint64_t savedRng = poolA.rngState;
    assert(swmp::GenerateRecruit(poolA, 1, tooPoor) == nullptr);
    assert(poolA.rngState == savedRng);
    assert(poolA.nextRecruitSeq == 1);
    assert(tooPoor == swmp::kDefaultRecruitHireCost - 1);
    assert(swmp::GenerateRecruit(poolA, 0, creditsA) == nullptr);
    assert(poolA.rngState == savedRng);

    std::unordered_set<std::string> recruitXmls;
    for (int i = 0; i < 12; ++i) {
        const uint8_t player = (i % 2 == 0) ? 1 : 2;
        const swmp::MercenaryEntry* r = swmp::GenerateRecruit(poolA, player, creditsA);
        assert(r != nullptr);
        assert(r->id == r->pilotXml);
        assert(r->id.rfind("MP_Recruit_", 0) == 0);
        assert(recruitXmls.insert(r->pilotXml).second);
        assert(!r->callsign.empty());
        assert(!r->portraitTemplate.empty());
        assert(!r->personalityTag.empty());
        assert(r->startingPassivePerks.empty());
        assert(r->startingActivePerks.empty());
        assert(!r->hasBlackMarketContacts);
        assert(r->hireCost == swmp::kDefaultRecruitHireCost);
        assert(r->ownerPlayer == player);
        assert(!r->dead);
        assert(r->isProcedural);
    }
    assert(creditsA == 100000 - 12 * swmp::kDefaultRecruitHireCost);
    assert(poolA.mercenaries.size() == swmp::kNamedMercenaryCount + 12);

    const std::string serialized = swmp::SerializeMercenaryPool(poolA);
    swmp::MercenaryPoolState poolB{};
    assert(swmp::DeserializeMercenaryPool(serialized, poolB));

    int32_t creditsSeqA = 50000;
    int32_t creditsSeqB = 50000;
    for (int i = 0; i < 12; ++i) {
        const swmp::MercenaryEntry* ra = swmp::GenerateRecruit(poolA, 1, creditsSeqA);
        const swmp::MercenaryEntry* rb = swmp::GenerateRecruit(poolB, 1, creditsSeqB);
        assert(ra != nullptr && rb != nullptr);
        assert(ra->id == rb->id);
        assert(ra->pilotXml == rb->pilotXml);
        assert(ra->callsign == rb->callsign);
        assert(ra->portraitTemplate == rb->portraitTemplate);
        assert(ra->personalityTag == rb->personalityTag);
        assert(ra->hireCost == rb->hireCost);
    }

    const uint64_t exhaustedRng = poolA.rngState;
    const int32_t exhaustedCredits = creditsSeqA;
    assert(swmp::GenerateRecruit(poolA, 1, creditsSeqA) == nullptr);
    assert(poolA.rngState == exhaustedRng);
    assert(creditsSeqA == exhaustedCredits);

    swmp::MercenaryPoolState zeroSeedPool = swmp::CreateDefaultMercenaryPool(0ULL);
    int32_t zeroSeedCredits = 5000;
    const swmp::MercenaryEntry* zr = swmp::GenerateRecruit(zeroSeedPool, 1, zeroSeedCredits);
    assert(zr != nullptr && zr->id == "MP_Recruit_01");
}

static void TestBlackMarketAccessAndProxy() {
    swmp::MercenaryPoolState pool = swmp::CreateDefaultMercenaryPool();
    swmp::FleetProfile p1Fleet;
    swmp::FleetProfile p2Fleet;

    auto st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(!st.p1HasAccess && !st.p2HasAccess && !st.p1CanProxyForP2 && !st.p2CanProxyForP1 && !st.sharedMarketOpen);

    int32_t p1Credits = 20000;
    int32_t p2Credits = 20000;
    assert(swmp::HireMercenary(pool, "merc_vesper", 1, p1Credits));

    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(st.p1HasAccess && !st.p2HasAccess && st.p1CanProxyForP2 && !st.p2CanProxyForP1 && st.sharedMarketOpen);

    swmp::FleetPilotProfile p2Spoof;
    p2Spoof.pilotId = "merc_vesper";
    p2Spoof.dead = false;
    p2Spoof.passivePerks = { swmp::kBlackMarketPerkId };
    p2Fleet.pilots.push_back(p2Spoof);
    assert(!swmp::HasBlackMarketAccess(pool, 2, p2Fleet));
    p2Fleet.pilots.clear();

    assert(swmp::HireMercenary(pool, "merc_jackal", 2, p2Credits));
    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(st.p1HasAccess && st.p2HasAccess && !st.p1CanProxyForP2 && !st.p2CanProxyForP1 && st.sharedMarketOpen);

    swmp::FleetPilotProfile p1Vesper;
    p1Vesper.pilotId = "merc_vesper";
    p1Vesper.dead = true;
    p1Vesper.passivePerks = { swmp::kBlackMarketPerkId };
    p1Fleet.pilots.push_back(p1Vesper);
    assert(!swmp::HasBlackMarketAccess(pool, 1, p1Fleet));

    p1Fleet.pilots.back().dead = false;
    assert(swmp::HasBlackMarketAccess(pool, 1, p1Fleet));

    assert(swmp::MarkMercenaryDead(pool, "merc_vesper"));
    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(!st.p1HasAccess && st.p2HasAccess && !st.p1CanProxyForP2 && st.p2CanProxyForP1 && st.sharedMarketOpen);

    // Released pool merc left as stale entry in fleet must not grant Black Market access
    swmp::MercenaryPoolState relPool = swmp::CreateDefaultMercenaryPool();
    swmp::FleetProfile relFleet;
    int32_t relCredits = 20000;
    assert(swmp::HireMercenary(relPool, "merc_marlowe", 1, relCredits));
    swmp::FleetPilotProfile relMarlowe;
    relMarlowe.pilotId = "merc_marlowe";
    relMarlowe.passivePerks = { swmp::kBlackMarketPerkId };
    relFleet.pilots.push_back(relMarlowe);
    assert(swmp::HasBlackMarketAccess(relPool, 1, relFleet));
    assert(swmp::ReleaseMercenary(relPool, "merc_marlowe", 1));
    assert(!swmp::HasBlackMarketAccess(relPool, 1, relFleet));

    assert(swmp::HireMercenary(relPool, "merc_marlowe", 1, relCredits));
    assert(swmp::HasBlackMarketAccess(relPool, 1, relFleet));
    assert(swmp::ReleaseMercenaryFromFleet(relPool, "merc_marlowe", 1, relFleet));
    assert(relFleet.pilots.empty());
    assert(swmp::FindMercenary(relPool, "merc_marlowe")->ownerPlayer == 0);
    assert(!swmp::HasBlackMarketAccess(relPool, 1, relFleet));

    swmp::FleetPilotProfile p2Jackal;
    p2Jackal.pilotId = "merc_jackal";
    p2Jackal.dead = true;
    p2Jackal.passivePerks = { swmp::kBlackMarketPerkId };
    p2Fleet.pilots.push_back(p2Jackal);
    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(!st.p1HasAccess && !st.p2HasAccess && !st.sharedMarketOpen);

    swmp::FleetPilotProfile p1Trained;
    p1Trained.pilotId = "custom_trained";
    p1Trained.dead = false;
    p1Trained.passivePerks = { swmp::kBlackMarketPerkId };
    p1Fleet.pilots.push_back(p1Trained);
    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(st.p1HasAccess && !st.p2HasAccess && st.p1CanProxyForP2 && st.sharedMarketOpen);

    p1Fleet.pilots.back().dead = true;
    st = swmp::EvaluateCoopBlackMarketStatus(pool, p1Fleet, p2Fleet);
    assert(!st.p1HasAccess && !st.sharedMarketOpen);
}

static void TestSerializationAndRejection() {
    swmp::MercenaryPoolState pool = swmp::CreateDefaultMercenaryPool(987654321ULL);
    int32_t credits = 50000;
    assert(swmp::HireMercenary(pool, "merc_vesper", 1, credits));
    assert(swmp::HireMercenary(pool, "merc_kestrel", 2, credits));
    assert(swmp::MarkMercenaryDead(pool, "merc_kestrel"));
    const swmp::MercenaryEntry* r = swmp::GenerateRecruit(pool, 1, credits);
    assert(r != nullptr);
    pool.mercenaries[0].role = "Scout, Forward\\Recon";
    pool.mercenaries[0].personalityTag = "Calm\nMeasured";

    const std::string text = swmp::SerializeMercenaryPool(pool);
    swmp::MercenaryPoolState loaded{};
    assert(swmp::DeserializeMercenaryPool(text, loaded));

    assert(loaded.schemaVersion == pool.schemaVersion);
    assert(loaded.rngState == pool.rngState);
    assert(loaded.nextRecruitSeq == pool.nextRecruitSeq);
    assert(loaded.mercenaries.size() == pool.mercenaries.size());

    for (size_t i = 0; i < pool.mercenaries.size(); ++i) {
        const auto& a = pool.mercenaries[i];
        const auto& b = loaded.mercenaries[i];
        assert(a.id == b.id);
        assert(a.callsign == b.callsign);
        assert(a.pilotXml == b.pilotXml);
        assert(a.portraitTemplate == b.portraitTemplate);
        assert(a.role == b.role);
        assert(a.personalityTag == b.personalityTag);
        assert(a.startingPassivePerks == b.startingPassivePerks);
        assert(a.startingActivePerks == b.startingActivePerks);
        assert(a.hireCost == b.hireCost);
        assert(a.hasBlackMarketContacts == b.hasBlackMarketContacts);
        assert(a.ownerPlayer == b.ownerPlayer);
        assert(a.dead == b.dead);
        assert(a.isProcedural == b.isProcedural);
    }

    swmp::MercenaryPoolState bad{};
    assert(!swmp::DeserializeMercenaryPool("", bad));
    assert(!swmp::DeserializeMercenaryPool("[MercenaryPool]\nschema=99\nrng_state=1\nnext_recruit_seq=1\n", bad));
    assert(!swmp::DeserializeMercenaryPool("[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=0\n", bad));
    assert(!swmp::DeserializeMercenaryPool("[MercenaryPool]\nschema=1\nrng_state=abc\nnext_recruit_seq=1\n", bad));
    assert(!swmp::DeserializeMercenaryPool("[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\nunknown=2\n", bad));
    assert(!swmp::DeserializeMercenaryPool("[Unknown]\nfoo=bar\n", bad));

    const std::string badOwner =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=3\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(badOwner, bad));

    const std::string badCost =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=-5\nblack_market=0\nowner=0\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(badCost, bad));

    const std::string badSeqCollision =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=recruit_1\ncallsign=A\npilot_xml=Raymond\nportrait=Mercenary\n"
        "role=Recruit\npersonality=Dry\npassive_perks=\nactive_perks=\n"
        "hire_cost=1200\nblack_market=0\nowner=1\ndead=0\nprocedural=1\n";
    assert(!swmp::DeserializeMercenaryPool(badSeqCollision, bad));

    const std::string badEscape =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\\qB\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=0\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(badEscape, bad));

    const std::string missingField =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=0\ndead=0\n";
    assert(!swmp::DeserializeMercenaryPool(missingField, bad));

    const std::string dupId =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=0\ndead=0\nprocedural=0\n"
        "[Mercenary.1]\nid=m1\ncallsign=B\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=0\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(dupId, bad));

    const std::string badBool =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=\nactive_perks=\n"
        "hire_cost=100\nblack_market=maybe\nowner=0\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(badBool, bad));

    const std::string badCsv =
        "[MercenaryPool]\nschema=1\nrng_state=1\nnext_recruit_seq=1\n"
        "[Mercenary.0]\nid=m1\ncallsign=A\npilot_xml=Ace\nportrait=ace\n"
        "role=R\npersonality=P\npassive_perks=Piloting_1,\nactive_perks=\n"
        "hire_cost=100\nblack_market=0\nowner=0\ndead=0\nprocedural=0\n";
    assert(!swmp::DeserializeMercenaryPool(badCsv, bad));
}

static void TestDeadRecruitRecyclingAndPrune() {
    swmp::MercenaryPoolState pool = swmp::CreateDefaultMercenaryPool(424242ULL);
    int32_t credits = 100000;
    for (size_t i = 0; i < swmp::kMaxRecruitPoolSize; ++i) {
        const swmp::MercenaryEntry* r = swmp::GenerateRecruit(pool, (i % 2 == 0) ? 1 : 2, credits);
        assert(r != nullptr);
    }
    const uint64_t fullRng = pool.rngState;
    const uint32_t fullSeq = pool.nextRecruitSeq;
    const int32_t fullCredits = credits;
    assert(swmp::GenerateRecruit(pool, 1, credits) == nullptr);
    assert(pool.rngState == fullRng && pool.nextRecruitSeq == fullSeq && credits == fullCredits);

    assert(swmp::MarkMercenaryDead(pool, "MP_Recruit_03"));
    assert(swmp::MarkMercenaryDead(pool, "mp_recruit_17"));
    assert(swmp::FindMercenary(pool, "MP_Recruit_03")->dead);
    assert(swmp::FindMercenary(pool, "MP_Recruit_17")->dead);

    const swmp::MercenaryEntry* recycled1 = swmp::GenerateRecruit(pool, 2, credits);
    assert(recycled1 != nullptr);
    assert(recycled1->id == "MP_Recruit_03");
    assert(!recycled1->dead && recycled1->isProcedural && recycled1->ownerPlayer == 2);

    const swmp::MercenaryEntry* recycled2 = swmp::GenerateRecruit(pool, 1, credits);
    assert(recycled2 != nullptr);
    assert(recycled2->id == "MP_Recruit_17");
    assert(!recycled2->dead && recycled2->isProcedural && recycled2->ownerPlayer == 1);

    assert(pool.nextRecruitSeq == fullSeq + 2);
    assert(pool.mercenaries.size() == swmp::kNamedMercenaryCount + swmp::kMaxRecruitPoolSize);
    assert(swmp::GenerateRecruit(pool, 1, credits) == nullptr);

    const std::string text = swmp::SerializeMercenaryPool(pool);
    swmp::MercenaryPoolState roundTripped{};
    assert(swmp::DeserializeMercenaryPool(text, roundTripped));
    assert(roundTripped.nextRecruitSeq == pool.nextRecruitSeq);
    assert(roundTripped.mercenaries.size() == pool.mercenaries.size());

    swmp::FleetProfile p1Fleet;
    swmp::FleetProfile p2Fleet;
    swmp::FleetPilotProfile alive05;
    alive05.pilotId = "MP_Recruit_05";
    alive05.dead = false;
    p1Fleet.pilots.push_back(alive05);
    swmp::FleetPilotProfile dead06;
    dead06.pilotId = "MP_Recruit_06";
    dead06.dead = true;
    p2Fleet.pilots.push_back(dead06);

    assert(swmp::MarkMercenaryDead(pool, "MP_Recruit_05"));
    assert(swmp::MarkMercenaryDead(pool, "MP_Recruit_06"));
    const size_t pruned = swmp::PruneDeadRecruits(pool, &p1Fleet, &p2Fleet);
    assert(pruned == 1);
    assert(swmp::FindMercenary(pool, "MP_Recruit_05") != nullptr);
    assert(swmp::FindMercenary(pool, "MP_Recruit_06") == nullptr);
    assert(p1Fleet.pilots.size() == 1);
    assert(p2Fleet.pilots.empty());
}

int main() {
    TestDefaultPool();
    TestSharedExclusivityCreditsReleaseAndPermadeath();
    TestDeterministicProceduralRecruits();
    TestDeadRecruitRecyclingAndPrune();
    TestBlackMarketAccessAndProxy();
    TestSerializationAndRejection();
    std::printf("[PASS] test_mercenary_pool: all assertions passed\n");
    return 0;
}
