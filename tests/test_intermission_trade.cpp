#include "../src/game/HangarCatalog.h"
#include "../src/game/IntermissionTrade.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace {

int32_t FindCount(const std::vector<swmp::FleetInventoryItem>& inv, const std::string& name, bool isShip) {
    int32_t total = 0;
    for (const auto& item : inv) {
        if (item.name == name && item.isShip == isShip) {
            total += item.count;
        }
    }
    return total;
}

size_t CountStacks(const std::vector<swmp::FleetInventoryItem>& inv, const std::string& name, bool isShip) {
    size_t stacks = 0;
    for (const auto& item : inv) {
        if (item.name == name && item.isShip == isShip) {
            ++stacks;
        }
    }
    return stacks;
}

size_t CountModule(const std::vector<std::string>& mods, const std::string& name) {
    size_t n = 0;
    for (const auto& m : mods) {
        if (m == name) ++n;
    }
    return n;
}

void TestLootTable() {
    swmp::FleetProfile p1{};
    swmp::FleetProfile p2{};
    p1.portStorage.push_back({"LC1", 1, false});

    std::vector<swmp::LootEntry> raw = {
        {0, {"LC1", 2, false}, 1, false, 0},
        {0, {"", 3, false}, 1, false, 0},
        {0, {"HC2", 0, false}, 2, false, 0},
        {0, {"HC2", 1, false}, 2, false, 0},
        {0, {"SRM3", 4, false}, 1, false, 0},
        {0, {"Excalibur", 1, true}, 2, false, 0},
    };

    swmp::LootTableState table{};
    swmp::InitLootTable(table, raw, 99);
    assert(table.currentTurnPlayer == 1);
    assert(table.entries.size() == 4);
    assert(table.entries[0].entryId == 1 && table.entries[0].collectedByPlayer == 1);
    assert(table.entries[1].entryId == 2 && table.entries[1].collectedByPlayer == 2);
    assert(table.entries[2].entryId == 3 && table.entries[2].collectedByPlayer == 1);
    assert(table.entries[3].entryId == 4 && table.entries[3].collectedByPlayer == 2);

    assert(!swmp::ClaimLootItem(table, 1, 2, p2));
    assert(!swmp::ClaimLootItem(table, 1, 0, p1));
    assert(!swmp::ClaimLootItem(table, 999, 1, p1));
    assert(!swmp::PassLootTurn(table, 2));
    assert(!swmp::PassLootTurn(table, 3));

    assert(swmp::ClaimLootItem(table, 1, 1, p1));
    assert(table.currentTurnPlayer == 2);
    assert(table.entries[0].claimed && table.entries[0].claimedByPlayer == 1);
    assert(FindCount(p1.portStorage, "LC1", false) == 3);
    assert(CountStacks(p1.portStorage, "LC1", false) == 1);

    assert(!swmp::ClaimLootItem(table, 1, 2, p2));
    assert(swmp::PassLootTurn(table, 2));
    assert(table.currentTurnPlayer == 1);

    const uint32_t dist = swmp::AutoDistributeRemaining(table, p1, p2);
    assert(dist == 3);
    assert(FindCount(p1.portStorage, "HC2", false) == 1);
    assert(FindCount(p2.portStorage, "SRM3", false) == 4);
    assert(FindCount(p1.portStorage, "Excalibur", true) == 1);
    assert(table.currentTurnPlayer == 2);
    assert(swmp::AutoDistributeRemaining(table, p1, p2) == 0);

    swmp::FleetProfile overflowFleet{};
    overflowFleet.portStorage.push_back({"LC1", std::numeric_limits<int32_t>::max(), false});
    swmp::LootTableState ovTable{};
    swmp::InitLootTable(ovTable, {{0, {"LC1", 1, false}, 1, false, 0}}, 1);
    assert(!swmp::ClaimLootItem(ovTable, 1, 1, overflowFleet));
    assert(!ovTable.entries[0].claimed);
    assert(ovTable.currentTurnPlayer == 1);
}

void TestDirectTransfer() {
    swmp::FleetProfile p1{};
    swmp::FleetProfile p2{};
    p1.portStorage.push_back({"AC2", 2, false});
    p1.portStorage.push_back({"AC2", 3, false});
    p1.portStorage.push_back({"Tiger", 1, true});
    p1.mothershipCargo.push_back({"SRM2", 5, false});

    p2.portStorage.push_back({"AC2", 4, false});
    p2.mothershipCargo.push_back({"SRM2", 1, false});

    assert(!swmp::TransferItemBetweenPlayers(p1, p1, "AC2", false, 1, true));
    assert(!swmp::TransferItemBetweenPlayers(p1, p2, "", false, 1, true));
    assert(!swmp::TransferItemBetweenPlayers(p1, p2, "AC2", false, 0, true));
    assert(!swmp::TransferItemBetweenPlayers(p1, p2, "AC2", false, -2, true));
    assert(!swmp::TransferItemBetweenPlayers(p1, p2, "AC2", false, 6, true));
    assert(!swmp::TransferItemBetweenPlayers(p1, p2, "AC2", true, 1, true));

    assert(swmp::TransferItemBetweenPlayers(p1, p2, "AC2", false, 4, true));
    assert(FindCount(p1.portStorage, "AC2", false) == 1);
    assert(FindCount(p2.portStorage, "AC2", false) == 8);
    assert(CountStacks(p2.portStorage, "AC2", false) == 1);

    assert(swmp::TransferItemBetweenPlayers(p1, p2, "Tiger", true, 1, true));
    assert(CountStacks(p1.portStorage, "Tiger", true) == 0);
    assert(FindCount(p2.portStorage, "Tiger", true) == 1);

    assert(swmp::TransferItemBetweenPlayers(p1, p2, "SRM2", false, 3, false));
    assert(FindCount(p1.mothershipCargo, "SRM2", false) == 2);
    assert(FindCount(p2.mothershipCargo, "SRM2", false) == 4);

    swmp::FleetProfile fullDst{};
    fullDst.portStorage.push_back({"AC2", std::numeric_limits<int32_t>::max(), false});
    assert(!swmp::TransferItemBetweenPlayers(p1, fullDst, "AC2", false, 1, true));
    assert(FindCount(p1.portStorage, "AC2", false) == 1);
}

void TestLoansAndSettlement() {
    swmp::FleetProfile p1{};
    swmp::FleetProfile p2{};
    swmp::LoanLedger ledger{};

    p1.portStorage.push_back({"LC1", 5, false});
    p1.portStorage.push_back({"HC2", 2, false});
    p1.portStorage.push_back({"Excalibur", 1, true});
    p2.portStorage.push_back({"RG1", 2, false});

    assert(swmp::LoanItemForNextMission(ledger, 1, p1, 1, p1, "LC1", false, 1) == 0);
    assert(swmp::LoanItemForNextMission(ledger, 0, p1, 2, p2, "LC1", false, 1) == 0);
    assert(swmp::LoanItemForNextMission(ledger, 1, p1, 2, p2, "LC1", false, 9) == 0);

    const uint32_t loanLc1 = swmp::LoanItemForNextMission(ledger, 1, p1, 2, p2, "LC1", false, 4);
    const uint32_t loanHc2 = swmp::LoanItemForNextMission(ledger, 1, p1, 2, p2, "HC2", false, 2);
    const uint32_t loanShip = swmp::LoanItemForNextMission(ledger, 1, p1, 2, p2, "Excalibur", true, 1);
    const uint32_t loanRg1 = swmp::LoanItemForNextMission(ledger, 2, p2, 1, p1, "RG1", false, 2);
    assert(loanLc1 == 1 && loanHc2 == 2 && loanShip == 3 && loanRg1 == 4);
    assert(ledger.nextLoanId == 5);
    assert(FindCount(p1.portStorage, "LC1", false) == 1);
    assert(FindCount(p2.portStorage, "LC1", false) == 4);

    // Move LC1 across: 1 in portStorage, 1 in cargo, 1 on alive pilot, 1 on mothership, plus 1 decoy on dead pilot
    p2.portStorage.clear();
    p2.portStorage.push_back({"LC1", 1, false});
    p2.portStorage.push_back({"HC2", 1, false});
    p2.mothershipCargo.push_back({"LC1", 1, false});
    p2.mothershipCargo.push_back({"HC2", 1, false});
    p2.mothershipModules.push_back("LC1");

    swmp::FleetPilotProfile alivePilot{};
    alivePilot.pilotId = "Ace";
    alivePilot.dead = false;
    alivePilot.mountedModules = {"LC1", "Excalibur"};
    swmp::FleetPilotProfile deadPilot{};
    deadPilot.pilotId = "Ghost";
    deadPilot.dead = true;
    deadPilot.mountedModules = {"LC1"};
    p2.pilots = {alivePilot, deadPilot};

    // Ship Excalibur is NOT in portStorage or cargo; mounted decoy must NOT be pulled as a ship!
    // P1 keeps RG1 only in cargo; P1 mothership survives.
    p1.portStorage.erase(p1.portStorage.begin() + 1); // remove RG1 from portStorage
    p1.mothershipCargo.push_back({"RG1", 1, false});  // 1 RG1 lost

    const auto summary = swmp::ResolveLoansAfterMission(ledger, p1, p2, false, false);
    assert(summary.returnedCount == 7); // 4 LC1 + 2 HC2 + 0 Excalibur + 1 RG1
    assert(summary.lostCount == 2);     // 1 Excalibur + 1 RG1
    const int32_t expectedLoss = static_cast<int32_t>(
        swmp::LookupSalvageCreditValue("Excalibur") + swmp::LookupSalvageCreditValue("RG1"));
    assert(summary.totalLostReplacementValue == expectedLoss);
    assert(FindCount(p1.portStorage, "LC1", false) == 5);
    assert(FindCount(p1.portStorage, "HC2", false) == 2);
    assert(FindCount(p2.portStorage, "RG1", false) == 1);
    assert(CountModule(p2.pilots[0].mountedModules, "LC1") == 0);
    assert(CountModule(p2.pilots[0].mountedModules, "Excalibur") == 1);
    assert(CountModule(p2.pilots[1].mountedModules, "LC1") == 1);
    assert(CountModule(p2.mothershipModules, "LC1") == 0);

    for (const auto& rec : ledger.records) {
        assert(!rec.active);
    }
    const auto noopSummary = swmp::ResolveLoansAfterMission(ledger, p1, p2, false, false);
    assert(noopSummary.returnedCount == 0 && noopSummary.lostCount == 0 && noopSummary.totalLostReplacementValue == 0);

    // Borrower mothership destroyed: portStorage copy survives, cargo & mounted copies are lost!
    swmp::FleetProfile d1{};
    swmp::FleetProfile d2{};
    swmp::LoanLedger dLedger{};
    d1.portStorage.push_back({"PLC1", 3, false});
    const uint32_t dLoan = swmp::LoanItemForNextMission(dLedger, 1, d1, 2, d2, "PLC1", false, 3);
    assert(dLoan == 1);

    d2.portStorage.clear();
    d2.portStorage.push_back({"PLC1", 1, false});
    d2.mothershipCargo.push_back({"PLC1", 1, false});
    d2.mothershipModules.push_back("PLC1");

    const auto destroySummary = swmp::ResolveLoansAfterMission(dLedger, d1, d2, false, true);
    assert(destroySummary.returnedCount == 1);
    assert(destroySummary.lostCount == 2);
    assert(destroySummary.totalLostReplacementValue ==
           static_cast<int32_t>(swmp::LookupSalvageCreditValue("PLC1") * 2u));
    assert(FindCount(d1.portStorage, "PLC1", false) == 1);
    assert(FindCount(d2.portStorage, "PLC1", false) == 0);
    assert(FindCount(d2.mothershipCargo, "PLC1", false) == 1);
    assert(CountModule(d2.mothershipModules, "PLC1") == 1);
    assert(destroySummary.returnedLoanIds.size() == 1 && destroySummary.returnedLoanIds[0] == 1);
    assert(destroySummary.lostLoanIds.size() == 1 && destroySummary.lostLoanIds[0] == 1);

    // Borrowed ship flown by a surviving pilot must return to owner (without spare -> pilot docked with empty hull)
    swmp::FleetProfile s1{};
    swmp::FleetProfile s2{};
    swmp::LoanLedger sLedger{};
    s1.portStorage.push_back({"stormcrow_pl0", 1, true});
    const uint32_t shipLoan = swmp::LoanItemForNextMission(sLedger, 1, s1, 2, s2, "stormcrow_pl0", true, 1);
    assert(shipLoan == 1);
    s2.portStorage.clear();
    swmp::FleetPilotProfile viper{};
    viper.pilotId = "Viper";
    viper.shipHull = "stormcrow_pl0";
    viper.docked = false;
    viper.dead = false;
    s2.pilots.push_back(viper);
    const auto shipSum = swmp::ResolveLoansAfterMission(sLedger, s1, s2, false, false);
    assert(shipSum.returnedCount == 1 && shipSum.lostCount == 0);
    assert(FindCount(s1.portStorage, "stormcrow_pl0", true) == 1);
    assert(s2.pilots[0].shipHull.empty() && s2.pilots[0].docked);

    // Borrowed ship flown by a surviving pilot when borrower has a spare hull in portStorage
    swmp::FleetProfile sp1{};
    swmp::FleetProfile sp2{};
    swmp::LoanLedger spLedger{};
    sp1.portStorage.push_back({"stormcrow_pl0", 1, true});
    assert(swmp::LoanItemForNextMission(spLedger, 1, sp1, 2, sp2, "stormcrow_pl0", true, 1) == 1);
    sp2.portStorage.clear();
    sp2.portStorage.push_back({"excalibur_pl0", 1, true});
    swmp::FleetPilotProfile phantom{};
    phantom.pilotId = "Phantom";
    phantom.shipHull = "Stormcrow_pl0";
    sp2.pilots.push_back(phantom);
    const auto spareSum = swmp::ResolveLoansAfterMission(spLedger, sp1, sp2, false, true);
    assert(spareSum.returnedCount == 1 && spareSum.lostCount == 0);
    assert(FindCount(sp1.portStorage, "stormcrow_pl0", true) == 1);
    assert(sp2.pilots[0].shipHull == "excalibur_pl0");
    assert(FindCount(sp2.portStorage, "excalibur_pl0", true) == 0);

    // Borrower mothership destroyed: module mounted on surviving fighter is still recovered!
    swmp::FleetProfile fm1{};
    swmp::FleetProfile fm2{};
    swmp::LoanLedger fmLedger{};
    fm1.portStorage.push_back({"LC2", 2, false});
    assert(swmp::LoanItemForNextMission(fmLedger, 1, fm1, 2, fm2, "LC2", false, 2) == 1);
    fm2.portStorage.clear();
    fm2.mothershipCargo.push_back({"LC2", 1, false});
    swmp::FleetPilotProfile intactFighter{};
    intactFighter.pilotId = "Viper";
    intactFighter.shipHull = "excalibur_pl0";
    intactFighter.mountedModules.push_back("LC2");
    fm2.pilots.push_back(intactFighter);
    const auto fmSum = swmp::ResolveLoansAfterMission(fmLedger, fm1, fm2, false, true);
    assert(fmSum.returnedCount == 1 && fmSum.lostCount == 1);
    assert(FindCount(fm1.portStorage, "LC2", false) == 1);
    assert(fm2.pilots[0].mountedModules.empty());

    // Prevent re-loaning actively borrowed units (back to owner or exceeding unencumbered stock)
    swmp::FleetProfile rl1{};
    swmp::FleetProfile rl2{};
    swmp::LoanLedger rlLedger{};
    rl1.portStorage.push_back({"eagle_pl0", 1, true});
    rl2.portStorage.push_back({"eagle_pl0", 1, true});
    assert(swmp::LoanItemForNextMission(rlLedger, 1, rl1, 2, rl2, "eagle_pl0", true, 1) == 1);
    assert(FindCount(rl2.portStorage, "eagle_pl0", true) == 2);
    assert(swmp::LoanItemForNextMission(rlLedger, 2, rl2, 1, rl1, "eagle_pl0", true, 2) == 0);
    assert(swmp::LoanItemForNextMission(rlLedger, 2, rl2, 1, rl1, "eagle_pl0", true, 1) == 2);
    assert(swmp::LoanItemForNextMission(rlLedger, 2, rl2, 1, rl1, "eagle_pl0", true, 1) == 0);
}

void TestSharedFund() {
    swmp::FleetProfile p1{};
    p1.credits = 50000;
    int32_t shared = 10000;

    assert(!swmp::ContributeToSharedFund(p1, shared, 0));
    assert(!swmp::ContributeToSharedFund(p1, shared, -100));
    assert(!swmp::ContributeToSharedFund(p1, shared, 60000));
    assert(swmp::ContributeToSharedFund(p1, shared, 25000));
    assert(p1.credits == 25000 && shared == 35000);

    assert(!swmp::WithdrawFromSharedFund(p1, shared, 0));
    assert(!swmp::WithdrawFromSharedFund(p1, shared, -10));
    assert(!swmp::WithdrawFromSharedFund(p1, shared, 40000));
    assert(swmp::WithdrawFromSharedFund(p1, shared, 15000));
    assert(p1.credits == 40000 && shared == 20000);

    int32_t maxShared = std::numeric_limits<int32_t>::max();
    assert(!swmp::ContributeToSharedFund(p1, maxShared, 1));
    assert(p1.credits == 40000 && maxShared == std::numeric_limits<int32_t>::max());

    swmp::FleetProfile richFleet{};
    richFleet.credits = std::numeric_limits<int32_t>::max();
    assert(!swmp::WithdrawFromSharedFund(richFleet, shared, 1));
    assert(richFleet.credits == std::numeric_limits<int32_t>::max() && shared == 20000);

    int32_t negShared = -50;
    assert(!swmp::ContributeToSharedFund(p1, negShared, 10));
}

void TestLoanLedgerSerialization() {
    swmp::LoanLedger empty{};
    const std::string emptyText = swmp::SerializeLoanLedger(empty);
    swmp::LoanLedger parsedEmpty{};
    assert(swmp::DeserializeLoanLedger(emptyText, parsedEmpty));
    assert(parsedEmpty.nextLoanId == 1 && parsedEmpty.records.empty());

    swmp::LoanLedger ledger{};
    ledger.nextLoanId = 10;
    ledger.records = {
        {2, "LC2", false, 3, 1, 2, true},
        {9, "Excalibur", true, 1, 2, 1, false},
    };
    const std::string text = swmp::SerializeLoanLedger(ledger);
    swmp::LoanLedger parsed{};
    assert(swmp::DeserializeLoanLedger(text, parsed));
    assert(parsed.nextLoanId == 10);
    assert(parsed.records.size() == 2);
    assert(parsed.records[0].loanId == 2 && parsed.records[0].itemName == "LC2" &&
           !parsed.records[0].isShip && parsed.records[0].count == 3 &&
           parsed.records[0].ownerPlayer == 1 && parsed.records[0].borrowerPlayer == 2 &&
           parsed.records[0].active);
    assert(parsed.records[1].loanId == 9 && parsed.records[1].itemName == "Excalibur" &&
           parsed.records[1].isShip && parsed.records[1].count == 1 &&
           parsed.records[1].ownerPlayer == 2 && parsed.records[1].borrowerPlayer == 1 &&
           !parsed.records[1].active);

    const std::string withCrlf =
        "# comment line\r\n"
        "[Meta]\r\n"
        "schema=1\r\n"
        "next_loan_id=2\r\n"
        "; another comment\r\n"
        "[Loan.0]\r\n"
        "id=1\r\n"
        "item=SRM3\r\n"
        "kind=mod\r\n"
        "count=4\r\n"
        "owner=1\r\n"
        "borrower=2\r\n"
        "active=true\r\n";
    swmp::LoanLedger parsedCrlf{};
    assert(swmp::DeserializeLoanLedger(withCrlf, parsedCrlf));
    assert(parsedCrlf.records.size() == 1 && parsedCrlf.records[0].active);

    const std::vector<std::string> badInputs = {
        "",
        "schema=1\nnext_loan_id=1\n",
        "[Meta]\nschema=2\nnext_loan_id=1\n",
        "[Meta]\nschema=1\n",
        "[Meta]\nnext_loan_id=1\n",
        "[Meta]\nschema=1\nnext_loan_id=0\n",
        "[Meta]\nschema=1\nnext_loan_id=1\nextra=1\n",
        "[Meta]\nschema=1\nnext_loan_id=1\n[Meta]\nschema=1\nnext_loan_id=1\n",
        "[Meta]\nschema=1\nnext_loan_id=1\n[Unknown]\nfoo=bar\n",
        "[Meta]\nschema=1\nnext_loan_id=1\n[Loan.abc]\nid=1\n",
        "[Meta]\nschema=1\nnext_loan_id=1\nno_equals_here\n",
        "[Meta]\nschema=1\nnext_loan_id=1\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=2\n",
        "[Meta]\nschema=1\nnext_loan_id=1\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=laser\ncount=1\nowner=1\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=0\nowner=1\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=-1\nowner=1\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=1\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=1\nowner=3\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=2\nactive=maybe\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=1abc\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=2\nactive=1\n",
        "[Meta]\nschema=1\nnext_loan_id=99999999999999\n",
        "[Meta]\nschema=1\nnext_loan_id=5\n[Loan.0]\nid=2\nitem=LC1\nkind=mod\ncount=1\nowner=1\nborrower=2\nactive=1\n"
            "[Loan.1]\nid=2\nitem=HC2\nkind=mod\ncount=1\nowner=2\nborrower=1\nactive=0\n",
    };

    for (const auto& bad : badInputs) {
        swmp::LoanLedger guard = parsed;
        assert(!swmp::DeserializeLoanLedger(bad, guard));
        assert(guard.nextLoanId == parsed.nextLoanId);
        assert(guard.records.size() == parsed.records.size());
    }
}

void TestLootTableSerializationAndSalvageDelta() {
    swmp::LootTableState empty{};
    const std::string emptyText = swmp::SerializeLootTable(empty);
    swmp::LootTableState parsedEmpty{};
    assert(swmp::DeserializeLootTable(emptyText, parsedEmpty));
    assert(parsedEmpty.currentTurnPlayer == 1 && parsedEmpty.nextEntryId == 1 && parsedEmpty.entries.empty());

    swmp::LootTableState table{};
    table.currentTurnPlayer = 2;
    table.nextEntryId = 5;
    table.entries = {
        { 1, { "LC2", 2, false }, 1, false, 0 },
        { 4, { "Excalibur_pl0", 1, true }, 2, true, 1 },
    };
    const std::string text = swmp::SerializeLootTable(table);
    swmp::LootTableState parsed{};
    assert(swmp::DeserializeLootTable(text, parsed));
    assert(parsed.currentTurnPlayer == 2 && parsed.nextEntryId == 5 && parsed.entries.size() == 2);
    assert(parsed.entries[0].entryId == 1 && !parsed.entries[0].claimed && parsed.entries[0].claimedByPlayer == 0);
    assert(parsed.entries[1].entryId == 4 && parsed.entries[1].claimed && parsed.entries[1].claimedByPlayer == 1);

    const char* badInputs[] = {
        "[Meta]\nschema=2\ncurrent_turn=1\nnext_entry_id=1\n",
        "[Meta]\nschema=1\ncurrent_turn=3\nnext_entry_id=1\n",
        "[Meta]\nschema=1\ncurrent_turn=1\nnext_entry_id=1\nunknown=1\n",
        "[Meta]\nschema=1\ncurrent_turn=1\nnext_entry_id=2\n[Loot.0]\nid=2\nitem=LC2\nkind=mod\ncount=1\ncollected_by=1\nclaimed=0\nclaimed_by=0\n",
        "[Meta]\nschema=1\ncurrent_turn=1\nnext_entry_id=5\n[Loot.0]\nid=1\nitem=LC2\nkind=mod\ncount=1\ncollected_by=1\nclaimed=1\nclaimed_by=0\n",
        "[Meta]\nschema=1\ncurrent_turn=1\nnext_entry_id=5\n[Loot.0]\nid=1\nitem=LC2\nkind=mod\ncount=1\ncollected_by=1\nclaimed=0\nclaimed_by=1\n",
        "[Meta]\nschema=1\ncurrent_turn=1\nnext_entry_id=5\n[Loot.0]\nid=1\nitem=LC2\nkind=mod\ncount=1\ncollected_by=1\nclaimed=0\nclaimed_by=0\n[Loot.1]\nid=1\nitem=AC2\nkind=mod\ncount=1\ncollected_by=2\nclaimed=0\nclaimed_by=0\n",
    };
    for (const char* bad : badInputs) {
        swmp::LootTableState guard = parsed;
        assert(!swmp::DeserializeLootTable(bad, guard));
        assert(guard.nextEntryId == parsed.nextEntryId && guard.entries.size() == parsed.entries.size());
    }

    std::vector<swmp::FleetInventoryItem> preP1 = { { "AC2", 2, false }, { "SRM1", 4, false } };
    std::vector<swmp::FleetInventoryItem> postP1 = { { "ac2", 5, false }, { "SRM1", 2, false }, { "LC2", 1, false } };
    std::vector<swmp::FleetInventoryItem> preP2 = {};
    std::vector<swmp::FleetInventoryItem> postP2 = { { "Excalibur_pl0", 1, true } };
    auto delta = swmp::ExtractMissionSalvageDelta(preP1, postP1, preP2, postP2);
    assert(delta.size() == 3);
    assert(FindCount(postP1, "ac2", false) == 2);
    assert(FindCount(postP1, "SRM1", false) == 2);
    assert(FindCount(postP1, "LC2", false) == 0);
    assert(postP2.empty());
}

} // namespace

int main() {
    TestLootTable();
    TestDirectTransfer();
    TestLoansAndSettlement();
    TestSharedFund();
    TestLoanLedgerSerialization();
    TestLootTableSerializationAndSalvageDelta();
    std::printf("[PASS] test_intermission_trade: all assertions passed\n");
    return 0;
}
