#include "../src/game/ContractCatalog.h"
#include "../src/game/CoopCampaignSave.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

int main() {
    // 1. Contract catalog sanity (5 chained standard + recovery + debt repayment)
    const auto& catalog = swmp::GetContractCatalog();
    assert(catalog.size() == 7);
    const auto* c1 = swmp::FindContractById("coop_contract_01");
    const auto* c2 = swmp::FindContractById("coop_contract_02");
    const auto* c3 = swmp::FindContractById("coop_contract_03");
    const auto* c4 = swmp::FindContractById("coop_contract_04");
    const auto* c5 = swmp::FindContractById("coop_contract_05");
    const auto* cRec = swmp::FindContractById("coop_contract_recovery");
    const auto* cDebt = swmp::FindContractById("coop_contract_debt");
    assert(c1 != nullptr && c1->enemies.size() == 4 && c1->rewardCreditsTotal == 30000 && c1->kind == swmp::ContractKind::Standard);
    assert(c2 != nullptr && c2->enemies.size() == 5 && c2->rewardCreditsTotal == 50000 && c2->kind == swmp::ContractKind::Standard);
    assert(c3 != nullptr && c3->prerequisiteContractId == "coop_contract_02" && swmp::GetContractTotalWaveCount(*c3) == 2 && !c3->openingRadio.empty());
    assert(c4 != nullptr && c4->prerequisiteContractId == "coop_contract_03" && swmp::GetContractTotalWaveCount(*c4) == 2 && !c4->openingRadio.empty());
    assert(c5 != nullptr && c5->prerequisiteContractId == "coop_contract_04" && swmp::GetContractTotalWaveCount(*c5) == 3 && !c5->openingRadio.empty());
    assert(cRec != nullptr && cRec->enemies.size() == 3 && cRec->kind == swmp::ContractKind::RecoveryEasy && cRec->repeatable);
    assert(cDebt != nullptr && cDebt->enemies.size() == 6 && cDebt->kind == swmp::ContractKind::DebtRepayment && cDebt->repeatable && !cDebt->openingRadio.empty());
    assert(c2->prerequisiteContractId == "coop_contract_01");

    for (const auto& c : catalog) {
        std::set<uint32_t> seenNetIds;
        for (const auto& e : c.enemies) {
            assert(e.netId >= 3000u && e.hull && e.hull[0] && e.pilotId && e.pilotId[0]);
            assert(seenNetIds.insert(e.netId).second);
        }
        for (const auto& w : c.reinforcementWaves) {
            assert(!w.enemies.empty() && !w.onTriggerRadio.empty() && w.questTitle && w.questDesc);
            for (const auto& e : w.enemies) {
                assert(e.netId >= 3000u && e.hull && e.hull[0] && e.pilotId && e.pilotId[0]);
                assert(seenNetIds.insert(e.netId).second);
            }
        }
    }

    // Availability matrix (no debt vs active debt)
    assert(swmp::IsContractAvailable(*c1, false, {}));
    assert(!swmp::IsContractAvailable(*c2, false, {}));
    assert(swmp::IsContractAvailable(*c2, false, { "coop_contract_01" }));
    assert(!swmp::IsContractAvailable(*c3, false, { "coop_contract_01" }));
    assert(swmp::IsContractAvailable(*c3, false, { "coop_contract_01", "coop_contract_02" }));
    assert(swmp::IsContractAvailable(*c4, false, { "coop_contract_01", "coop_contract_02", "coop_contract_03" }));
    assert(swmp::IsContractAvailable(*c5, false, { "coop_contract_01", "coop_contract_02", "coop_contract_03", "coop_contract_04" }));
    assert(swmp::IsContractAvailable(*cRec, false, { "coop_contract_01", "coop_contract_02" }));
    assert(!swmp::IsContractAvailable(*cDebt, false, {}));
    assert(!swmp::IsContractAvailable(*c1, true, {}));
    assert(!swmp::IsContractAvailable(*c3, true, { "coop_contract_01", "coop_contract_02" }));
    assert(!swmp::IsContractAvailable(*c5, true, { "coop_contract_01", "coop_contract_02", "coop_contract_03", "coop_contract_04" }));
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
    assert(parsed.schemaVersion == swmp::kCoopCampaignSaveSchemaVersion);
    assert(parsed.revision == 1);
    assert(parsed.mercenaryPool.mercenaries.size() == swmp::kNamedMercenaryCount);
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

    // 9. Legacy v1 save backward compatibility and corrupt v2 block rejection
    {
        std::string v1Text =
            "[Campaign]\n"
            "schema=1\n"
            "revision=4\n"
            "last_synced_revision=3\n"
            "campaign_id=legacy_v1\n"
            "pair_key=arek|dawid\n"
            "player1_name=Dawid\n"
            "player2_name=Arek\n"
            "active_contract=\n"
            "completed=coop_contract_01\n"
            "shared_credits=250\n"
            "player1_debt=0\n"
            "player2_debt=0\n\n"
            "<<<BEGIN_FLEET_1>>>\n" + swmp::SerializeFleetProfile(save.player1Fleet) + "<<<END_FLEET_1>>>\n\n"
            "<<<BEGIN_FLEET_2>>>\n" + swmp::SerializeFleetProfile(save.player2Fleet) + "<<<END_FLEET_2>>>\n";
        swmp::CoopCampaignSave loadedV1{};
        assert(swmp::DeserializeCoopCampaignSave(v1Text, loadedV1));
        assert(loadedV1.schemaVersion == 1);
        assert(loadedV1.mercenaryPool.mercenaries.size() == swmp::kNamedMercenaryCount);
        assert(loadedV1.loanLedger.records.empty());
        assert(swmp::IsMailCompleted(loadedV1.mailInbox, "coop_contract_01"));

        const std::string badMercBlock = v1Text + "\n<<<BEGIN_MERCENARY_POOL>>>\n[MercenaryPool]\nschema=99\n<<<END_MERCENARY_POOL>>>\n";
        swmp::CoopCampaignSave badV2{};
        assert(!swmp::DeserializeCoopCampaignSave(badMercBlock, badV2));
        const std::string truncatedLoan = v1Text + "\n<<<BEGIN_LOAN_LEDGER>>>\n[LoanLedger]\n";
        assert(!swmp::DeserializeCoopCampaignSave(truncatedLoan, badV2));
    }

    // 10. Campaign Core v2 round-trip, Port mercs, Black Market + permadeath, hull assignment & release
    {
        swmp::CoopCampaignSave v2 = swmp::CreateStarterCampaignSave("core_v2", "Dawid", "Arek");
        v2.player1Fleet.credits = 50000;
        v2.player2Fleet.credits = 50000;
        v2.player1Fleet.portStorage = { { "excalibur_pl0", 2, true }, { "lc2", 1, false } };

        assert(swmp::HireCampaignMercenary(v2, "merc_vesper", 1, "excalibur_pl0"));
        assert(v2.player1Fleet.portStorage[0].count == 1);
        auto bm = swmp::EvaluateCampaignBlackMarket(v2);
        assert(bm.p1HasAccess && !bm.p2HasAccess && bm.p1CanProxyForP2 && bm.sharedMarketOpen);

        assert(swmp::HireCampaignMercenary(v2, "merc_kestrel", 1, ""));
        bool kestrelGrounded = false;
        for (const auto& p : v2.player1Fleet.pilots) {
            if (p.pilotId == "merc_kestrel") {
                kestrelGrounded = (p.shipHull.empty() && p.docked);
            }
        }
        assert(kestrelGrounded);

        assert(swmp::AssignCampaignPilotHull(v2, 1, "merc_kestrel", "excalibur_pl0"));
        for (auto& p : v2.player1Fleet.pilots) {
            if (p.pilotId == "merc_kestrel") {
                p.mountedModules = { "ac2" };
            }
        }
        assert(swmp::AssignCampaignPilotHull(v2, 1, "merc_kestrel", ""));
        bool hasAc2Back = false;
        bool hasHullBack = false;
        for (const auto& it : v2.player1Fleet.portStorage) {
            if (!it.isShip && it.name == "ac2" && it.count == 1) hasAc2Back = true;
            if (it.isShip && it.name == "excalibur_pl0" && it.count == 1) hasHullBack = true;
        }
        assert(hasAc2Back && hasHullBack);

        assert(swmp::AssignCampaignPilotHull(v2, 1, "merc_kestrel", "excalibur_pl0"));
        for (auto& p : v2.player1Fleet.pilots) {
            if (p.pilotId == "merc_kestrel") p.mountedModules = { "lc2" };
        }
        assert(swmp::ReleaseCampaignMercenary(v2, "merc_kestrel", 1));
        assert(swmp::FindMercenary(v2.mercenaryPool, "merc_kestrel")->ownerPlayer == 0);
        int32_t lc2Count = 0;
        int32_t hullCount = 0;
        for (const auto& it : v2.player1Fleet.portStorage) {
            if (!it.isShip && it.name == "lc2") lc2Count += it.count;
            if (it.isShip && it.name == "excalibur_pl0") hullCount += it.count;
        }
        assert(lc2Count == 2 && hullCount == 1);

        assert(swmp::MarkCampaignMailRead(v2, "coop_contract_01"));
        assert(!swmp::MarkCampaignMailRead(v2, "coop_contract_01"));
        assert(swmp::MarkCampaignMailAccepted(v2, "coop_contract_01"));

        const uint32_t loanId = swmp::LoanCampaignItem(v2, 1, 2, "lc2", false, 1);
        assert(loanId > 0);
        assert(swmp::ContributeCampaignSharedFund(v2, 1, 1000));
        assert(swmp::WithdrawCampaignSharedFund(v2, 2, 400));
        assert(v2.sharedCreditsPool == 600);
        assert(swmp::TransferCampaignItem(v2, 1, 2, "ac2", false, 1, true));

        const std::string v2Ser = swmp::SerializeCoopCampaignSave(v2);
        swmp::CoopCampaignSave v2Parsed{};
        assert(swmp::DeserializeCoopCampaignSave(v2Ser, v2Parsed));
        assert(swmp::ComputeCampaignContentHash(v2) == swmp::ComputeCampaignContentHash(v2Parsed));
        assert(swmp::FindMercenary(v2Parsed.mercenaryPool, "merc_vesper")->ownerPlayer == 1);
        assert(v2Parsed.loanLedger.records.size() == 1);
        assert(swmp::IsMailAccepted(v2Parsed.mailInbox, "coop_contract_01"));

        const std::wstring v2Path = L"test_coop_campaign_v2_tmp.save";
        assert(swmp::SaveCoopCampaignToFile(v2Path, v2));
        assert(swmp::RecordCampaignPilotPermadeath(v2Path, 1, "merc_vesper"));
        swmp::CoopCampaignSave afterMercDeath{};
        assert(swmp::LoadCoopCampaignFromFile(v2Path, afterMercDeath));
        assert(swmp::FindMercenary(afterMercDeath.mercenaryPool, "merc_vesper")->dead);
        bm = swmp::EvaluateCampaignBlackMarket(afterMercDeath);
        assert(!bm.p1HasAccess && !bm.sharedMarketOpen);
        _wremove(v2Path.c_str());
    }

    // 11. Automatic loan settlement on victory/defeat, mail unlocking & debt lock, recruit recycling in save
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("loans_mail", "P1", "P2");
        s.player1Fleet.credits = 100000;
        s.player2Fleet.credits = 100000;
        s.player1Fleet.portStorage = { { "lc2", 1, false }, { "excalibur_pl0", 1, true }, { "ac2", 1, false } };

        auto mailsStart = swmp::GetCampaignAvailableMails(s);
        assert(mailsStart.size() == 2);
        bool hasC1Start = false;
        bool hasRecStart = false;
        for (const auto& m : mailsStart) {
            if (m.contractId == "coop_contract_01") hasC1Start = true;
            if (m.contractId == "coop_contract_recovery") hasRecStart = true;
        }
        assert(hasC1Start && hasRecStart);

        const uint32_t l1 = swmp::LoanCampaignItem(s, 1, 2, "lc2", false, 1);
        const uint32_t l2 = swmp::LoanCampaignItem(s, 1, 2, "excalibur_pl0", true, 1);
        assert(l1 > 0 && l2 > 0);
        swmp::LoanResolutionSummary vicLoans{};
        swmp::ApplyContractVictory(s, "coop_contract_01", 30000, nullptr, nullptr, false, &vicLoans);
        assert(vicLoans.returnedCount == 2 && vicLoans.lostCount == 0);
        assert(swmp::IsMailCompleted(s.mailInbox, "coop_contract_01"));

        auto mailsAfterC1 = swmp::GetCampaignAvailableMails(s);
        bool hasC2 = false;
        for (const auto& m : mailsAfterC1) {
            if (m.contractId == "coop_contract_02") hasC2 = true;
        }
        assert(hasC2);

        const uint32_t lc = swmp::LoanCampaignItem(s, 1, 2, "ac2", false, 1);
        const uint32_t ls = swmp::LoanCampaignItem(s, 1, 2, "excalibur_pl0", true, 1);
        assert(lc > 0 && ls > 0);
        s.player2Fleet.portStorage.clear();
        s.player2Fleet.mothershipCargo.push_back({ "ac2", 1, false });
        for (auto& p : s.player2Fleet.pilots) {
            if (p.pilotId == "Viper") p.shipHull = "excalibur_pl0";
        }
        swmp::ContractDefeatInput def{};
        def.contractId = "coop_contract_02";
        def.player2BaseDestroyed = true;
        const auto dsum = swmp::ApplyContractDefeat(s, def, nullptr, nullptr);
        assert(dsum.loanResolution.lostCount == 1);
        assert(dsum.loanResolution.returnedCount == 1);
        bool viperGrounded = false;
        for (const auto& p : s.player2Fleet.pilots) {
            if (p.pilotId == "Viper") viperGrounded = (p.shipHull.empty() && p.docked);
        }
        assert(viperGrounded);

        s.player1Debt = 5000;
        auto mailsDebt = swmp::GetCampaignAvailableMails(s);
        assert(mailsDebt.size() == 1 && mailsDebt[0].contractId == "coop_contract_debt");
        s.player1Debt = 0;

        for (size_t i = 0; i < swmp::kMaxRecruitPoolSize; ++i) {
            const auto* r = swmp::HireCampaignRecruit(s, 1, "");
            assert(r != nullptr);
        }
        assert(swmp::HireCampaignRecruit(s, 1, "") == nullptr);
        swmp::ContractDefeatInput podKill{};
        podKill.contractId = "coop_contract_02";
        podKill.isRetreat = true;
        podKill.driftingPods.push_back({ 1u, "MP_Recruit_04" });
        swmp::ApplyContractDefeat(s, podKill, nullptr, nullptr);
        const auto* r25 = swmp::HireCampaignRecruit(s, 1, "");
        assert(r25 != nullptr && r25->id == "MP_Recruit_04");
        int count04 = 0;
        for (const auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "MP_Recruit_04") {
                ++count04;
                assert(!p.dead);
            }
        }
        assert(count04 == 1);
    }

    // 12. PR #11 review regression tests: truncated v2, LoadEx, loan guards/return, CAS save
    {
        swmp::CoopCampaignSave v2 = swmp::CreateStarterCampaignSave("pr11_fixes", "P1", "P2");
        v2.player1Fleet.credits = 50000;
        v2.player2Fleet.credits = 50000;
        assert(swmp::HireCampaignMercenary(v2, "merc_vesper", 1, ""));
        const std::string fullV2 = swmp::SerializeCoopCampaignSave(v2);

        const size_t mercPos = fullV2.find("<<<BEGIN_MERCENARY_POOL>>>");
        assert(mercPos != std::string::npos);
        swmp::CoopCampaignSave truncated{};
        assert(!swmp::DeserializeCoopCampaignSave(fullV2.substr(0, mercPos), truncated));

        const size_t loansPos = fullV2.find("<<<BEGIN_LOAN_LEDGER>>>");
        assert(loansPos != std::string::npos);
        assert(!swmp::DeserializeCoopCampaignSave(fullV2.substr(0, loansPos), truncated));

        const std::wstring missingPath = L"test_nonexistent_pr11_save.save";
        _wremove(missingPath.c_str());
        assert(swmp::LoadCoopCampaignFromFileEx(missingPath, truncated) == swmp::CampaignSaveLoadResult::NotFound);

        const std::wstring corruptPath = L"test_corrupt_pr11_save.save";
        {
            FILE* f = _wfopen(corruptPath.c_str(), L"wb");
            assert(f != nullptr);
            const char* junk = "[Campaign]\nschema=99\nrevision=1\n";
            fwrite(junk, 1, strlen(junk), f);
            fclose(f);
        }
        assert(swmp::LoadCoopCampaignFromFileEx(corruptPath, truncated) == swmp::CampaignSaveLoadResult::ParseError);
        assert(!swmp::SaveCoopCampaignIfRevisionMatches(corruptPath, v2, 1));
        assert(swmp::LoadCoopCampaignFromFileEx(corruptPath, truncated) == swmp::CampaignSaveLoadResult::ParseError);
        _wremove(corruptPath.c_str());

        const std::wstring casPath = L"test_cas_pr11_save.save";
        _wremove(casPath.c_str());
        swmp::CoopCampaignSave cas = swmp::CreateStarterCampaignSave("cas_test", "P1", "P2");
        assert(swmp::SaveCoopCampaignIfRevisionMatches(casPath, cas, 0));
        assert(swmp::LoadCoopCampaignFromFileEx(casPath, truncated) == swmp::CampaignSaveLoadResult::Ok);
        assert(truncated.revision == 1);

        swmp::CoopCampaignSave missionRev2 = cas;
        missionRev2.revision = 2;
        assert(swmp::SaveCoopCampaignToFile(casPath, missionRev2));

        swmp::CoopCampaignSave stalePort = cas;
        stalePort.revision = 2;
        assert(!swmp::SaveCoopCampaignIfRevisionMatches(casPath, stalePort, 1));
        assert(swmp::LoadCoopCampaignFromFileEx(casPath, truncated) == swmp::CampaignSaveLoadResult::Ok);
        assert(truncated.revision == 2);

        swmp::CoopCampaignSave freshPort = missionRev2;
        freshPort.revision = 3;
        assert(swmp::SaveCoopCampaignIfRevisionMatches(casPath, freshPort, 2));
        assert(swmp::LoadCoopCampaignFromFileEx(casPath, truncated) == swmp::CampaignSaveLoadResult::Ok);
        assert(truncated.revision == 3);
        _wremove(casPath.c_str());

        swmp::CoopCampaignSave ls = swmp::CreateStarterCampaignSave("loan_guards", "P1", "P2");
        ls.player1Fleet.portStorage = { { "eagle_pl0", 1, true }, { "ac2", 3, false } };
        ls.player2Fleet.portStorage.clear();

        assert(swmp::LoanCampaignItem(ls, 1, 2, "eagle_pl0", true, 1) > 0);
        const uint32_t revBeforeReLoan = ls.revision;
        assert(swmp::LoanCampaignItem(ls, 2, 1, "eagle_pl0", true, 1) == 0);
        assert(ls.revision == revBeforeReLoan);

        swmp::LoanResolutionSummary vic1{};
        swmp::ApplyContractVictory(ls, "coop_contract_01", 0, nullptr, nullptr, false, &vic1);
        assert(vic1.returnedCount == 1 && vic1.lostCount == 0);
        assert(ls.player1Fleet.portStorage.size() == 2);

        ls.loanLedger.records.clear();
        assert(swmp::LoanCampaignItem(ls, 1, 2, "eagle_pl0", true, 1) > 0);
        assert(swmp::TransferCampaignItem(ls, 2, 1, "eagle_pl0", true, 1, true));
        assert(!ls.loanLedger.records.back().active);
        swmp::LoanResolutionSummary vic2{};
        swmp::ApplyContractVictory(ls, "coop_contract_01", 0, nullptr, nullptr, false, &vic2);
        assert(vic2.returnedCount == 0 && vic2.lostCount == 0);

        ls.loanLedger.records.clear();
        assert(swmp::LoanCampaignItem(ls, 1, 2, "ac2", false, 3) > 0);
        assert(swmp::TransferCampaignItem(ls, 2, 1, "ac2", false, 1, true));
        assert(ls.loanLedger.records.back().active && ls.loanLedger.records.back().count == 2);
        swmp::LoanResolutionSummary vic3{};
        swmp::ApplyContractVictory(ls, "coop_contract_01", 0, nullptr, nullptr, false, &vic3);
        assert(vic3.returnedCount == 2 && vic3.lostCount == 0);
        int32_t p1Ac2 = 0;
        for (const auto& it : ls.player1Fleet.portStorage) {
            if (!it.isShip && it.name == "ac2") p1Ac2 += it.count;
        }
        assert(p1Ac2 == 3);
    }

    // 13. Schema v3: backward-compat v2 load, truncated v3 rejection, persistent salvage loot draft
    {
        swmp::CoopCampaignSave v2 = swmp::CreateStarterCampaignSave("legacy_v2", "P1", "P2");
        v2.schemaVersion = 2;
        const std::string fullV3 = swmp::SerializeCoopCampaignSave(v2);
        const size_t lootPos = fullV3.find("<<<BEGIN_LOOT_TABLE>>>");
        assert(lootPos != std::string::npos);

        swmp::CoopCampaignSave loadedV2{};
        assert(swmp::DeserializeCoopCampaignSave(fullV3.substr(0, lootPos), loadedV2));
        assert(loadedV2.schemaVersion == 2 && !swmp::HasPendingCampaignLoot(loadedV2));

        swmp::CoopCampaignSave v3 = swmp::CreateStarterCampaignSave("strict_v3", "P1", "P2");
        assert(v3.schemaVersion == swmp::kCoopCampaignSaveSchemaVersion);
        const std::string strictV3Text = swmp::SerializeCoopCampaignSave(v3);
        const size_t strictLootPos = strictV3Text.find("<<<BEGIN_LOOT_TABLE>>>");
        assert(strictLootPos != std::string::npos);
        swmp::CoopCampaignSave badV3{};
        assert(!swmp::DeserializeCoopCampaignSave(strictV3Text.substr(0, strictLootPos), badV3));

        swmp::CoopCampaignSave ls = swmp::CreateStarterCampaignSave("loot_draft", "P1", "P2");
        ls.player1Fleet.portStorage = { { "vc1", 1, false } };
        ls.player1Fleet.mothershipCargo = { { "ac2", 1, false } };
        ls.player2Fleet.mothershipCargo.clear();
        assert(swmp::LoanCampaignItem(ls, 1, 2, "vc1", false, 1) > 0);
        ls.player2Fleet.portStorage.clear();
        ls.player2Fleet.mothershipCargo = { { "vc1", 1, false } };

        swmp::FleetProfile expP1 = ls.player1Fleet;
        expP1.mothershipCargo = { { "ac2", 3, false }, { "lc2", 1, false } };
        swmp::FleetProfile expP2 = ls.player2Fleet;

        swmp::LoanResolutionSummary vicLoans{};
        swmp::ApplyContractVictory(ls, "coop_contract_01", 30000, &expP1, &expP2, false, &vicLoans, true);
        assert(vicLoans.returnedCount == 1 && vicLoans.lostCount == 0);
        assert(swmp::HasPendingCampaignLoot(ls));
        assert(ls.pendingLootTable.entries.size() == 2);

        int32_t p1CargoAc2 = 0;
        for (const auto& it : ls.player1Fleet.mothershipCargo) {
            if (!it.isShip && it.name == "ac2") p1CargoAc2 += it.count;
        }
        assert(p1CargoAc2 == 1);

        int32_t p1PortVc1 = 0;
        for (const auto& it : ls.player1Fleet.portStorage) {
            if (!it.isShip && it.name == "vc1") p1PortVc1 += it.count;
        }
        assert(p1PortVc1 == 1);

        const std::string draftText = swmp::SerializeCoopCampaignSave(ls);
        swmp::CoopCampaignSave draftLoaded{};
        assert(swmp::DeserializeCoopCampaignSave(draftText, draftLoaded));
        assert(swmp::ComputeCampaignContentHash(ls) == swmp::ComputeCampaignContentHash(draftLoaded));
        assert(swmp::HasPendingCampaignLoot(draftLoaded));

        const uint32_t firstId = draftLoaded.pendingLootTable.entries[0].entryId;
        assert(swmp::ClaimCampaignLootItem(draftLoaded, firstId, 1));
        assert(swmp::PassCampaignLootTurn(draftLoaded, 2));
        assert(swmp::AutoDistributeCampaignLoot(draftLoaded) == 1);
        assert(!swmp::HasPendingCampaignLoot(draftLoaded));
    }

    // 14. PR #12 review fixes: unmounted own module != salvage, loaned dup != masked, firstPick alternation
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("pr12_own_mod", "P1", "P2");
        for (auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") p.mountedModules = { "RG1" };
        }
        swmp::FleetProfile expP1 = s.player1Fleet;
        for (auto& p : expP1.pilots) {
            if (p.pilotId == "Ace") p.mountedModules.clear();
        }
        expP1.mothershipCargo = { { "RG1", 1, false } };
        swmp::ApplyContractVictory(s, "coop_contract_01", 0, &expP1, nullptr, false, nullptr, true);
        assert(!swmp::HasPendingCampaignLoot(s));
        int32_t cargoRg1 = 0;
        for (const auto& it : s.player1Fleet.mothershipCargo) {
            if (!it.isShip && it.name == "RG1") cargoRg1 += it.count;
        }
        assert(cargoRg1 == 1);

        for (auto& p : s.player1Fleet.pilots) {
            if (p.pilotId == "Ace") p.mountedModules = { "RG1" };
        }
        s.player1Fleet.mothershipCargo.clear();
        expP1 = s.player1Fleet;
        for (auto& p : expP1.pilots) {
            if (p.pilotId == "Ace") p.mountedModules.clear();
        }
        expP1.mothershipCargo = { { "RG1", 2, false } };
        swmp::ApplyContractVictory(s, "coop_contract_recovery", 0, &expP1, nullptr, false, nullptr, true);
        assert(swmp::HasPendingCampaignLoot(s));
        assert(s.pendingLootTable.entries.size() == 1 &&
               s.pendingLootTable.entries[0].item.name == "RG1" &&
               s.pendingLootTable.entries[0].item.count == 1);
        cargoRg1 = 0;
        for (const auto& it : s.player1Fleet.mothershipCargo) {
            if (!it.isShip && it.name == "RG1") cargoRg1 += it.count;
        }
        assert(cargoRg1 == 1);
    }
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("pr12_loan_dup", "P1", "P2");
        s.player1Fleet.portStorage = { { "RG1", 1, false } };
        s.player2Fleet.mothershipCargo.clear();
        assert(swmp::LoanCampaignItem(s, 1, 2, "RG1", false, 1) > 0);
        s.player2Fleet.portStorage.clear();
        s.player2Fleet.mothershipCargo = { { "RG1", 1, false } };

        swmp::FleetProfile expP2 = s.player2Fleet;
        expP2.mothershipCargo = { { "RG1", 2, false } };
        swmp::LoanResolutionSummary loans{};
        swmp::ApplyContractVictory(s, "coop_contract_01", 0, nullptr, &expP2, false, &loans, true);
        assert(loans.returnedCount == 1 && loans.lostCount == 0);
        assert(swmp::HasPendingCampaignLoot(s));
        assert(s.pendingLootTable.entries.size() == 1 &&
               s.pendingLootTable.entries[0].item.name == "RG1" &&
               s.pendingLootTable.entries[0].item.count == 1 &&
               s.pendingLootTable.entries[0].collectedByPlayer == 2u);
        assert(s.player2Fleet.mothershipCargo.empty());
    }
    {
        swmp::CoopCampaignSave s = swmp::CreateStarterCampaignSave("pr12_firstpick", "P1", "P2");
        uint8_t expected[4] = { 1, 2, 1, 2 };
        for (int i = 0; i < 4; ++i) {
            swmp::FleetProfile expP1 = s.player1Fleet;
            expP1.mothershipCargo.push_back({ "LC1", 1, false });
            swmp::ApplyContractVictory(s, "coop_contract_recovery", 0, &expP1, nullptr, false, nullptr, true);
            assert(swmp::HasPendingCampaignLoot(s));
            assert(s.pendingLootTable.currentTurnPlayer == expected[i]);
            swmp::AutoDistributeCampaignLoot(s);
        }
    }

    {
        swmp::CoopCampaignSave a = swmp::CreateStarterCampaignSave("camp_alpha", "Dawid", "Arek");
        swmp::CoopCampaignSave b = swmp::CreateStarterCampaignSave("CAMP_ALPHA", "arek", "dawid");
        swmp::CoopCampaignSave c = swmp::CreateStarterCampaignSave("camp_beta", "Dawid", "Arek");
        swmp::CoopCampaignSave d = swmp::CreateStarterCampaignSave("camp_alpha", "Dawid", "Bob");
        swmp::CoopCampaignSave e = a;
        e.campaignId.clear();
        assert(swmp::AreSameCampaignIdentity(a, b));
        assert(!swmp::AreSameCampaignIdentity(a, c));
        assert(!swmp::AreSameCampaignIdentity(a, d));
        assert(!swmp::AreSameCampaignIdentity(a, e));
        const std::string id1 = swmp::GenerateUniqueCampaignId("Dawid", "Arek");
        const std::string id2 = swmp::GenerateUniqueCampaignId("Dawid", "Arek");
        assert(!id1.empty() && !id2.empty() && id1 != id2);
    }

    _wremove(tmpPath.c_str());
    std::printf("[PASS] test_coop_campaign_save: all assertions passed (%zu bytes serialized)\n", serialized.size());
    return 0;
}
