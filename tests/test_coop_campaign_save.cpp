#include "../src/game/ContractCatalog.h"
#include "../src/game/CoopCampaignSave.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

int main() {
    // 1. Contract catalog sanity
    const auto& catalog = swmp::GetContractCatalog();
    assert(catalog.size() == 2);
    const auto* c1 = swmp::FindContractById("coop_contract_01");
    const auto* c2 = swmp::FindContractById("coop_contract_02");
    assert(c1 != nullptr && c1->enemies.size() == 4 && c1->rewardCreditsTotal == 30000);
    assert(c2 != nullptr && c2->enemies.size() == 5 && c2->rewardCreditsTotal == 50000);
    assert(c2->prerequisiteContractId == "coop_contract_01");

    // 2. Starter save + round-trip serialization + atomic file I/O
    swmp::CoopCampaignSave save = swmp::CreateStarterCampaignSave("cmp_test", "Dawid", "Arek");
    assert(save.revision == 1);
    assert(save.player1Fleet.credits == 5000 && save.player2Fleet.credits == 5000);
    assert(save.player1Fleet.pilots.size() == 3 && save.player2Fleet.pilots.size() == 3);
    save.activeContractId = "coop_contract_01";
    save.sharedCreditsPool = 1234;
    save.player1Debt = 500;
    save.player2Debt = 0;

    const std::string serialized = swmp::SerializeCoopCampaignSave(save);
    swmp::CoopCampaignSave parsed{};
    assert(swmp::DeserializeCoopCampaignSave(serialized, parsed));
    assert(parsed.schemaVersion == 1);
    assert(parsed.revision == 1);
    assert(parsed.campaignId == "cmp_test");
    assert(parsed.player1Name == "Dawid" && parsed.player2Name == "Arek");
    assert(parsed.pairKey == "arek|dawid");
    assert(parsed.activeContractId == "coop_contract_01");
    assert(parsed.sharedCreditsPool == 1234);
    assert(parsed.player1Debt == 500);
    assert(parsed.player1Fleet.pilots.size() == 3);
    assert(parsed.player2Fleet.pilots.size() == 3);
    assert(swmp::ComputeCampaignContentHash(save) == swmp::ComputeCampaignContentHash(parsed));

    const std::wstring tmpPath = L"test_coop_campaign_tmp.save";
    assert(swmp::SaveCoopCampaignToFile(tmpPath, save));
    swmp::CoopCampaignSave fromDisk{};
    assert(swmp::LoadCoopCampaignFromFile(tmpPath, fromDisk));
    assert(swmp::ComputeCampaignContentHash(save) == swmp::ComputeCampaignContentHash(fromDisk));

    // Reject missing campaign header and malformed numeric values
    swmp::CoopCampaignSave bad{};
    assert(!swmp::DeserializeCoopCampaignSave("[Meta]\nschema=1\n", bad));
    const std::string badRevStr = std::string(serialized).replace(serialized.find("revision=1"), 10, "revision=2abc");
    assert(!swmp::DeserializeCoopCampaignSave(badRevStr, bad));

    // 3. Revision sync & divergence conflict matrix
    const uint64_t h1 = 0x1111ull;
    const uint64_t h2 = 0x2222ull;
    assert(swmp::ResolveCampaignSaveSync(3, 2, h1, 3, 2, h1) == swmp::CampaignSyncDecision::Equal);
    assert(swmp::ResolveCampaignSaveSync(3, 2, h1, 3, 2, h2) == swmp::CampaignSyncDecision::ConflictBothChanged);
    assert(swmp::ResolveCampaignSaveSync(5, 3, h1, 3, 3, h2) == swmp::CampaignSyncDecision::UseLocalNewer);
    assert(swmp::ResolveCampaignSaveSync(3, 3, h1, 5, 3, h2) == swmp::CampaignSyncDecision::UseRemoteNewer);
    assert(swmp::ResolveCampaignSaveSync(5, 2, h1, 4, 2, h2) == swmp::CampaignSyncDecision::ConflictBothChanged);
    assert(swmp::ResolveCampaignSaveSync(4, 2, h1, 5, 2, h2) == swmp::CampaignSyncDecision::ConflictBothChanged);

    // 4. Permadeath persists immediately without destroying hulls/modules
    assert(swmp::RecordCampaignPilotPermadeath(tmpPath, 1, "Corsair"));
    swmp::CoopCampaignSave afterDeath{};
    assert(swmp::LoadCoopCampaignFromFile(tmpPath, afterDeath));
    assert(afterDeath.revision == 2);
    bool foundCorsair = false;
    for (const auto& p : afterDeath.player1Fleet.pilots) {
        if (p.pilotId == "Corsair") {
            foundCorsair = true;
            assert(p.dead);
            assert(p.shipHull == "stormcrow_pl0");
        }
    }
    assert(foundCorsair);

    // 5. Contract victory merges XP/perks/cargo, splits credits 50/50, preserves XML hulls over MP_*, keeps dead=1
    swmp::FleetProfile expP1;
    expP1.credits = 5000;
    expP1.mothershipHull = "MP_1001"; // should NOT overwrite "mothership"
    expP1.mothershipCargo = { {"ac2", 2, false} };
    swmp::FleetPilotProfile expAce;
    expAce.pilotId = "Ace";
    expAce.shipHull = "MP_1002"; // should NOT overwrite "excalibur_pl0"
    expAce.experience = 612.5f;
    expAce.mountedModules = { "lc2" };
    expAce.passivePerks = { "Hard_to_Kill" };
    expAce.activePerks = { "boost_1" };
    expP1.pilots.push_back(expAce);
    swmp::FleetPilotProfile expCorsair;
    expCorsair.pilotId = "Corsair";
    expCorsair.dead = false; // must NOT resurrect dead=1 Corsair
    expP1.pilots.push_back(expCorsair);

    swmp::ApplyContractVictory(afterDeath, "coop_contract_01", 30000, &expP1, nullptr);
    assert(afterDeath.revision == 3);
    assert(swmp::HasCompletedContract(afterDeath, "coop_contract_01"));
    assert(afterDeath.activeContractId.empty());
    assert(afterDeath.player1Fleet.credits == 20000);
    assert(afterDeath.player2Fleet.credits == 20000);
    assert(afterDeath.player1Fleet.mothershipHull == "mothership");
    assert(afterDeath.player1Fleet.mothershipCargo.size() == 1);
    for (const auto& p : afterDeath.player1Fleet.pilots) {
        if (p.pilotId == "Ace") {
            assert(p.shipHull == "excalibur_pl0");
            assert(std::fabs(p.experience - 612.5f) < 0.01f);
            assert(p.mountedModules.size() == 1 && p.mountedModules[0] == "lc2");
            assert(p.passivePerks.size() == 1 && p.passivePerks[0] == "Hard_to_Kill");
            assert(p.activePerks.size() == 1 && p.activePerks[0] == "boost_1");
        } else if (p.pilotId == "Corsair") {
            assert(p.dead);
        }
    }

    // 6. Lower credits, cleared cargo, unread P2 credits (-1), and odd reward split (30001 -> 15000/15001)
    swmp::FleetProfile spentP1;
    spentP1.credits = 2000; // spent 3000 during contract
    spentP1.mothershipCargo.clear(); // emptied hold completely
    swmp::FleetProfile unreadP2;
    unreadP2.credits = -1; // non-local team credits unreadable on Host
    const int32_t p1Before = afterDeath.player1Fleet.credits;
    const int32_t p2Before = afterDeath.player2Fleet.credits;
    assert(p1Before == 20000 && p2Before == 20000);
    swmp::ApplyContractVictory(afterDeath, "coop_contract_02", 30001, &spentP1, &unreadP2);
    assert(afterDeath.player1Fleet.credits == 2000 + 15000);
    assert(afterDeath.player2Fleet.credits == p2Before + 15001);
    assert(afterDeath.player1Fleet.mothershipCargo.empty());

    _wremove(tmpPath.c_str());
    std::printf("[PASS] test_coop_campaign_save: all assertions passed (%zu bytes serialized)\n", serialized.size());
    return 0;
}
