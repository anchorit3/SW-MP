#include "../src/game/ContractCatalog.h"
#include "../src/game/ContractMail.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

static bool ContainsMailId(const std::vector<swmp::ContractMailEntry>& mails, const std::string& id) {
    for (const auto& m : mails) {
        if (m.contractId == id) return true;
    }
    return false;
}

int main() {
    const auto& catalog = swmp::GetContractCatalog();
    const auto& defaults = swmp::GetDefaultContractMails();
    assert(defaults.size() == catalog.size());
    assert(ContainsMailId(defaults, "coop_contract_01"));
    assert(ContainsMailId(defaults, "coop_contract_02"));
    assert(ContainsMailId(defaults, "coop_contract_03"));
    assert(ContainsMailId(defaults, "coop_contract_04"));
    assert(ContainsMailId(defaults, "coop_contract_05"));
    assert(ContainsMailId(defaults, "coop_contract_recovery"));
    assert(ContainsMailId(defaults, "coop_contract_debt"));

    for (const auto& m : defaults) {
        if (m.contractId == "coop_contract_03" || m.contractId == "coop_contract_04" || m.contractId == "coop_contract_05") {
            assert(m.briefingType == swmp::ContractBriefingType::LiveRadioMeeting);
        }
    }

    for (const auto& m : defaults) {
        const auto* c = swmp::FindContractById(m.contractId);
        assert(c != nullptr);
        assert(m.rewardCredits == c->rewardCreditsTotal);
        if (c->prerequisiteContractId.empty()) {
            assert(m.prerequisiteIds.empty());
        } else {
            assert(m.prerequisiteIds.size() == 1 && m.prerequisiteIds[0] == c->prerequisiteContractId);
        }
        assert(!m.senderCallsign.empty());
        assert(!m.titlePl.empty() && !m.titleEn.empty());
        assert(!m.bodyPl.empty() && !m.bodyEn.empty());
        assert(m.rewardCredits > 0);
        assert(m.difficulty >= 1);
        assert(m.suggestedPlayers == 2);
    }

    swmp::MailInboxState state;
    auto avail0 = swmp::GetAvailableMails(state, {}, false);
    assert(avail0.size() == 2);
    assert(ContainsMailId(avail0, "coop_contract_01"));
    assert(ContainsMailId(avail0, "coop_contract_recovery"));
    assert(!ContainsMailId(avail0, "coop_contract_02"));
    assert(!ContainsMailId(avail0, "coop_contract_debt"));

    auto availDebt = swmp::GetAvailableMails(state, {}, true);
    assert(availDebt.size() == 1);
    assert(availDebt[0].contractId == "coop_contract_debt");

    auto avail1 = swmp::GetAvailableMails(state, { "COOP_CONTRACT_01" }, false);
    assert(avail1.size() == 2);
    assert(ContainsMailId(avail1, "coop_contract_02"));
    assert(ContainsMailId(avail1, "coop_contract_recovery"));
    assert(!ContainsMailId(avail1, "coop_contract_01"));
    assert(!ContainsMailId(avail1, "coop_contract_debt"));

    auto avail2 = swmp::GetAvailableMails(state, { "coop_contract_01", "coop_contract_02" }, false);
    assert(avail2.size() == 2);
    assert(ContainsMailId(avail2, "coop_contract_03"));
    assert(ContainsMailId(avail2, "coop_contract_recovery"));

    auto availAll = swmp::GetAvailableMails(
        state, { "coop_contract_01", "coop_contract_02", "coop_contract_03", "coop_contract_04", "coop_contract_05" }, false);
    assert(availAll.size() == 1);
    assert(availAll[0].contractId == "coop_contract_recovery");

    swmp::MailInboxState stateCompleted;
    swmp::MarkMailCompleted(stateCompleted, "coop_contract_01");
    auto availFromState = swmp::GetAvailableMails(stateCompleted, {}, false);
    assert(availFromState.size() == 2);
    assert(ContainsMailId(availFromState, "coop_contract_02"));
    assert(ContainsMailId(availFromState, "coop_contract_recovery"));

    assert(!swmp::IsMailRead(state, "coop_contract_02"));
    swmp::MarkMailRead(state, "coop_contract_02");
    swmp::MarkMailRead(state, "COOP_CONTRACT_02");
    assert(swmp::IsMailRead(state, "coop_contract_02"));
    assert(state.readIds.size() == 1);

    swmp::MarkMailAccepted(state, "coop_contract_02");
    assert(swmp::IsMailAccepted(state, "coop_contract_02"));
    assert(!swmp::IsMailDeclined(state, "coop_contract_02"));

    swmp::MarkMailDeclined(state, "coop_contract_02");
    assert(!swmp::IsMailAccepted(state, "coop_contract_02"));
    assert(swmp::IsMailDeclined(state, "coop_contract_02"));

    swmp::MarkMailCompleted(state, "coop_contract_02");
    assert(swmp::IsMailCompleted(state, "coop_contract_02"));
    assert(!swmp::IsMailDeclined(state, "coop_contract_02"));

    const std::string ini = swmp::SerializeContractMailState(state);
    swmp::MailInboxState roundTrip;
    assert(swmp::DeserializeContractMailState(ini, roundTrip));
    assert(roundTrip.readIds == state.readIds);
    assert(roundTrip.acceptedIds == state.acceptedIds);
    assert(roundTrip.declinedIds == state.declinedIds);
    assert(roundTrip.completedIds == state.completedIds);

    const std::string crlfIni = "[ContractMail]\r\nschema=1\r\nread=coop_contract_01, COOP_CONTRACT_01, coop_contract_02\r\naccepted=coop_contract_02\r\ndeclined=\r\ncompleted=coop_contract_01\r\n";
    swmp::MailInboxState crlfParsed;
    assert(swmp::DeserializeContractMailState(crlfIni, crlfParsed));
    assert(crlfParsed.readIds.size() == 2);
    assert(swmp::IsMailAccepted(crlfParsed, "coop_contract_02"));
    assert(crlfParsed.declinedIds.empty());
    assert(swmp::IsMailCompleted(crlfParsed, "coop_contract_01"));

    swmp::MailInboxState bad;
    assert(!swmp::DeserializeContractMailState("schema=1\nread=coop_contract_01\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nread=coop_contract_01\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=2\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=1abc\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=1\nread\n", bad));

    const auto catAvail0 = swmp::GetAvailableContracts(false, {});
    assert(catAvail0.size() == 2);
    assert(swmp::ResolveSelectedContractId(false, {}, "") == "coop_contract_01");
    assert(swmp::ResolveSelectedContractId(false, {}, "coop_contract_02") == "coop_contract_01");
    assert(swmp::ResolveSelectedContractId(false, {}, "coop_contract_recovery") == "coop_contract_recovery");

    const auto catAvail1 = swmp::GetAvailableContracts(false, { "coop_contract_01" });
    assert(catAvail1.size() == 2);
    assert(swmp::ResolveSelectedContractId(false, { "coop_contract_01" }, "coop_contract_01") == "coop_contract_02");
    assert(swmp::ResolveSelectedContractId(false, { "coop_contract_01" }, "COOP_CONTRACT_02") == "coop_contract_02");

    const auto catAvailDebt = swmp::GetAvailableContracts(true, { "coop_contract_01" });
    assert(catAvailDebt.size() == 1 && catAvailDebt[0]->contractId == "coop_contract_debt");
    assert(swmp::ResolveSelectedContractId(true, { "coop_contract_01" }, "coop_contract_02") == "coop_contract_debt");

    std::printf("[PASS] test_contract_mail: all assertions passed (%zu bytes serialized)\n", ini.size());
    return 0;
}
