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
    const auto& defaults = swmp::GetDefaultContractMails();
    assert(defaults.size() == 4);
    assert(ContainsMailId(defaults, "coop_contract_01"));
    assert(ContainsMailId(defaults, "coop_contract_02"));
    assert(ContainsMailId(defaults, "coop_contract_03"));
    assert(ContainsMailId(defaults, "coop_contract_04"));

    for (const auto& m : defaults) {
        assert(!m.senderCallsign.empty());
        assert(!m.titlePl.empty() && !m.titleEn.empty());
        assert(!m.bodyPl.empty() && !m.bodyEn.empty());
        assert(m.rewardCredits > 0);
        assert(m.difficulty >= 1);
        assert(m.suggestedPlayers == 2);
        if (m.contractId == "coop_contract_01" || m.contractId == "coop_contract_02") {
            assert(m.briefingType == swmp::ContractBriefingType::Upfront);
        } else {
            assert(m.briefingType == swmp::ContractBriefingType::LiveRadioMeeting);
        }
    }

    swmp::MailInboxState state;
    auto avail0 = swmp::GetAvailableMails(state, {});
    assert(avail0.size() == 1);
    assert(avail0[0].contractId == "coop_contract_01");

    auto avail1 = swmp::GetAvailableMails(state, { "COOP_CONTRACT_01" });
    assert(avail1.size() == 3);
    assert(ContainsMailId(avail1, "coop_contract_01"));
    assert(ContainsMailId(avail1, "coop_contract_02"));
    assert(ContainsMailId(avail1, "coop_contract_03"));
    assert(!ContainsMailId(avail1, "coop_contract_04"));

    swmp::MarkMailCompleted(state, "coop_contract_02");
    auto avail2 = swmp::GetAvailableMails(state, { "coop_contract_01" });
    assert(avail2.size() == 4);
    assert(ContainsMailId(avail2, "coop_contract_04"));

    assert(!swmp::IsMailRead(state, "coop_contract_03"));
    swmp::MarkMailRead(state, "coop_contract_03");
    swmp::MarkMailRead(state, "COOP_CONTRACT_03");
    assert(swmp::IsMailRead(state, "coop_contract_03"));
    assert(state.readIds.size() == 2);

    swmp::MarkMailAccepted(state, "coop_contract_03");
    assert(swmp::IsMailAccepted(state, "coop_contract_03"));
    assert(!swmp::IsMailDeclined(state, "coop_contract_03"));

    swmp::MarkMailDeclined(state, "coop_contract_03");
    assert(!swmp::IsMailAccepted(state, "coop_contract_03"));
    assert(swmp::IsMailDeclined(state, "coop_contract_03"));

    swmp::MarkMailAccepted(state, "coop_contract_04");
    swmp::MarkMailCompleted(state, "coop_contract_03");
    assert(swmp::IsMailCompleted(state, "coop_contract_03"));
    assert(!swmp::IsMailDeclined(state, "coop_contract_03"));

    const std::string ini = swmp::SerializeContractMailState(state);
    swmp::MailInboxState roundTrip;
    assert(swmp::DeserializeContractMailState(ini, roundTrip));
    assert(roundTrip.readIds == state.readIds);
    assert(roundTrip.acceptedIds == state.acceptedIds);
    assert(roundTrip.declinedIds == state.declinedIds);
    assert(roundTrip.completedIds == state.completedIds);

    const std::string crlfIni = "[ContractMail]\r\nschema=1\r\nread=coop_contract_01, COOP_CONTRACT_01, coop_contract_03\r\naccepted=coop_contract_03\r\ndeclined=\r\ncompleted=coop_contract_01\r\n";
    swmp::MailInboxState crlfParsed;
    assert(swmp::DeserializeContractMailState(crlfIni, crlfParsed));
    assert(crlfParsed.readIds.size() == 2);
    assert(swmp::IsMailAccepted(crlfParsed, "coop_contract_03"));
    assert(crlfParsed.declinedIds.empty());
    assert(swmp::IsMailCompleted(crlfParsed, "coop_contract_01"));

    swmp::MailInboxState bad;
    assert(!swmp::DeserializeContractMailState("schema=1\nread=coop_contract_01\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nread=coop_contract_01\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=2\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=1abc\n", bad));
    assert(!swmp::DeserializeContractMailState("[ContractMail]\nschema=1\nread\n", bad));

    std::printf("[PASS] test_contract_mail: all assertions passed (%zu bytes serialized)\n", ini.size());
    return 0;
}
