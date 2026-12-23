#include "../src/game/ContractCatalog.h"
#include "../src/game/CoopCampaignSave.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

int main() {
    // 1. Contract catalog sanity (2 standard + recovery + debt repayment)
    const auto& catalog = swmp::GetContractCatalog();
    assert(catalog.size() == 4);
    const auto* c1 = swmp::FindContractById("coop_contract_01");
    const auto* c2 = swmp::FindContractById("coop_contract_02");
    const auto* cRec = swmp::FindContractById("coop_contract_recovery");
    const auto* cDebt = swmp::FindContractById("coop_contract_debt");
    assert(c1 != nullptr && c1->enemies.size() == 4 && c1->rewardCreditsTotal == 30000 && c1->kind == swmp::ContractKind::Standard);
    assert(c2 != nullptr && c2->enemies.size() == 5 && c2->rewardCreditsTotal == 50000 && c2->kind == swmp::ContractKind::Standard);
    assert(cRec != nullptr && cRec->enemies.size() == 3 && cRec->kind == swmp::ContractKind::RecoveryEasy && cRec->repeatable);
    assert(cDebt != nullptr && cDebt->enemies.size() == 6 && cDebt->kind == swmp::ContractKind::DebtRepayment && cDebt->repeatable);
    assert(c2->prerequisiteContractId == "coop_contract_01");

    // Availability matrix (no debt vs active debt)
    assert(swmp::IsContractAvailable(*c1, false, {}));
    assert(!swmp::IsContractAvailable(*c2, false, {}));
    assert(swmp::IsContractAvailable(*c2, false, { "coop_contract_01" }));
    assert(swmp::IsContractAvailable(*cRec, false, { "coop_contract_01", "coop_contract_02" }));
    assert(!swmp::IsContractAvailable(*cDebt, false, {}));
    assert(!swmp::IsContractAvailable(*c1, true, {}));
    assert(!swmp::IsContractAvailable(*cRec, true, {}));
    assert(swmp::IsContractAvailable(*cDebt, true, {}));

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

    // 7. Step 4 defeat rules: single-base loss, cargo wipe vs safe portStorage, drifting pods, debt & repayment
    swmp::CoopCampaignSave defSave = swmp::CreateStarterCampaignSave("step4_unit", "P1", "P2");
    defSave.player1Fleet.credits = 5000;
    defSave.player2Fleet.credits = 5000;
    defSave.player1Fleet.mothershipModules = { "turret_bg1", "turret_bg1", "turret_bg1", "turret_bg1" };
    defSave.player2Fleet.mothershipModules = { "turret_bg1", "turret_bg1", "turret_bg1", "turret_bg1" };
    defSave.player1Fleet.mothershipCargo = { { "ac2", 2, false } };
    defSave.player1Fleet.portStorage = { { "lc2", 1, false } };
    defSave.player2Fleet.mothershipCargo = { { "vc1", 1, false } };
    defSave.player2Fleet.portStorage = { { "ecm1", 1, false } };

    const int32_t baseRebuild = swmp::ComputeMothershipRebuildCost(defSave.player1Fleet);
    assert(baseRebuild == 22660);
    swmp::FleetProfile richerMs = defSave.player1Fleet;
    richerMs.mothershipModules.push_back("turret_bg2");
    assert(swmp::ComputeMothershipRebuildCost(richerMs) == 23020);
    swmp::FleetProfile unknownMs;
    unknownMs.mothershipModules = { "unknown_mod_xyz" };
    assert(swmp::ComputeMothershipRebuildCost(unknownMs) == 23500);

    swmp::FleetProfile lootedP1 = defSave.player1Fleet;
    lootedP1.mothershipCargo.push_back({ "plasma1", 3, false });
    lootedP1.credits = 99999;

    swmp::ContractDefeatInput defIn{};
    defIn.contractId = "coop_contract_01";
    defIn.player1BaseDestroyed = true;
    defIn.player2BaseDestroyed = false;
    defIn.driftingPods.push_back({ 1u, "Ace" });

    const auto defSum = swmp::ApplyContractDefeat(defSave, defIn, &lootedP1, nullptr);
    assert(defSum.player1RebuildCost == 22660);
    assert(defSum.player1PaidCredits == 5000);
    assert(defSum.player1AddedDebt == 17660);
    assert(defSum.player2RebuildCost == 0 && defSum.player2AddedDebt == 0);
    assert(defSum.lostPilotsCount == 1);
    assert(!swmp::HasCompletedContract(defSave, "coop_contract_01"));
    assert(defSave.activeContractId.empty());
    assert(defSave.player1Fleet.credits == 0);
    assert(defSave.player1Debt == 17660);
    assert(defSave.player2Debt == 0);
    assert(defSave.player1Fleet.mothershipCargo.empty());
    assert(defSave.player1Fleet.portStorage.size() == 1 && defSave.player1Fleet.portStorage[0].name == "lc2");
    assert(defSave.player2Fleet.mothershipCargo.size() == 1 && defSave.player2Fleet.mothershipCargo[0].name == "vc1");
    assert(defSave.player2Fleet.portStorage.size() == 1 && defSave.player2Fleet.portStorage[0].name == "ecm1");
    for (const auto& p : defSave.player1Fleet.pilots) {
        if (p.pilotId == "Ace") assert(p.dead);
        if (p.pilotId == "Corsair") assert(!p.dead);
    }

    // Retreat without base destruction: zero rebuild cost, cargo preserved, drifting pod dies
    swmp::ContractDefeatInput retIn{};
    retIn.contractId = "coop_contract_recovery";
    retIn.isRetreat = true;
    retIn.driftingPods.push_back({ 2u, "Viper" });
    const auto retSum = swmp::ApplyContractDefeat(defSave, retIn, nullptr, nullptr);
    assert(retSum.player1RebuildCost == 0 && retSum.player2RebuildCost == 0);
    assert(retSum.lostPilotsCount == 1);
    assert(defSave.player2Fleet.mothershipCargo.size() == 1);
    for (const auto& p : defSave.player2Fleet.pilots) {
        if (p.pilotId == "Viper") assert(p.dead);
    }

    // Debt repayment victory clears both players' debts and keeps Corsair alive
    swmp::ApplyContractVictory(defSave, "coop_contract_debt", 4000, nullptr, nullptr, true);
    assert(defSave.player1Debt == 0 && defSave.player2Debt == 0);
    assert(defSave.player1Fleet.credits == 2000);
    for (const auto& p : defSave.player1Fleet.pilots) {
        if (p.pilotId == "Corsair") assert(!p.dead);
        if (p.pilotId == "Ace") assert(p.dead);
    }

    // 8. Defeat/retreat module conservation (both cargo->fighter and fighter->cargo) + XP/perk retention
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("mod_cons_c2f", "P1", "P2");
        s.player1Fleet.mothershipCargo = { { "ac2", 1, false } };
        for (auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") p.mountedModules.clear();
        }
        swmp::FleetProfile exp = s.player1Fleet;
        exp.mothershipCargo.clear();
        for (auto& p : exp.pilots) {
            if (p.pilotId == "Ace") {
                p.mountedModules = { "ac2" };
                p.experience = 420.0f;
                p.passivePerks = { "Hard_to_Kill" };
                p.activePerks = { "boost_1" };
            }
        }
        swmp::ContractDefeatInput in{};
        in.contractId = "coop_contract_01";
        in.isRetreat = true;
        swmp::ApplyContractDefeat(s, in, &exp, nullptr);
        assert(s.player1Fleet.mothershipCargo.size() == 1 &&
               s.player1Fleet.mothershipCargo[0].name == "ac2" &&
               s.player1Fleet.mothershipCargo[0].count == 1);
        for (const auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") {
                assert(p.mountedModules.empty());
                assert(std::fabs(p.experience - 420.0f) < 0.01f);
                assert(p.passivePerks.size() == 1 && p.passivePerks[0] == "Hard_to_Kill");
                assert(p.activePerks.size() == 1 && p.activePerks[0] == "boost_1");
            }
        }
    }
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("mod_cons_f2c", "P1", "P2");
        s.player1Fleet.mothershipCargo.clear();
        for (auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") p.mountedModules = { "ac2" };
        }
        swmp::FleetProfile exp = s.player1Fleet;
        exp.mothershipCargo = { { "ac2", 1, false } };
        for (auto& p : exp.pilots) {
            if (p.pilotId == "Ace") p.mountedModules.clear();
        }
        swmp::ContractDefeatInput in{};
        in.contractId = "coop_contract_01";
        in.isRetreat = true;
        swmp::ApplyContractDefeat(s, in, &exp, nullptr);
        assert(s.player1Fleet.mothershipCargo.empty());
        for (const auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") {
                assert(p.mountedModules.size() == 1 && p.mountedModules[0] == "ac2");
            }
        }
    }

    _wremove(tmpPath.c_str());
    std::printf("[PASS] test_coop_campaign_save: all assertions passed (%zu bytes serialized)\n", serialized.size());
    return 0;
}
