#include "ContractCatalog.h"

#include <cctype>

namespace swmp {

namespace {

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

} // namespace

const std::vector<ContractDefinition>& GetContractCatalog() {
    static const std::vector<ContractDefinition> kCatalog = {
        {
            "coop_contract_01",
            "coop_contract_01",
            "Oczyszczenie Szlaku Korynt",
            "Piraci zablokowali szlak handlowy w sektorze Korynt. Zniszcz eskadre rajderow.",
            "",
            30000,
            ContractKind::Standard,
            false,
            {
                { "Excalibur_pir0", "PirateCaptain", -90.0f, 0.0f, 440.0f, 3101u },
                { "Naginata_pir0",  "PirateTough",   -30.0f, 0.0f, 460.0f, 3102u },
                { "Stormcrow_pir0", "PirateTough",    30.0f, 0.0f, 460.0f, 3103u },
                { "Hammerhead_pir0","PirateRookie",   90.0f, 0.0f, 440.0f, 3104u },
            }
        },
        {
            "coop_contract_02",
            "coop_contract_02",
            "Szturm na Posterunek Piratow",
            "Po oczyszczeniu szlaku pora uderzyc na posterunek piratow i wyeliminowac obrone.",
            "coop_contract_01",
            50000,
            ContractKind::Standard,
            false,
            {
                { "Tiger_pir0",      "PirateCaptain", -120.0f, 0.0f, 480.0f, 3201u },
                { "Excalibur_pir0",  "PirateTough",    -60.0f, 0.0f, 500.0f, 3202u },
                { "Hammerhead_pir0", "PirateTough",      0.0f, 0.0f, 520.0f, 3203u },
                { "Stormcrow_pir0",  "PirateTough",     60.0f, 0.0f, 500.0f, 3204u },
                { "Raptor_pir0",     "PirateRookie",   120.0f, 0.0f, 480.0f, 3205u },
            }
        },
        {
            "coop_contract_recovery",
            "coop_contract_recovery",
            "Patrol Zabezpieczajacy",
            "Latwy kontrakt ratunkowy: usun trzech zwiadowcow piratow ze szlaku.",
            "",
            12000,
            ContractKind::RecoveryEasy,
            true,
            {
                { "Excalibur_pir0",  "PirateTough",   -70.0f, 0.0f, 430.0f, 3301u },
                { "Hammerhead_pir0", "PirateRookie",    0.0f, 0.0f, 450.0f, 3302u },
                { "Naginata_pir0",   "PirateRookie",   70.0f, 0.0f, 430.0f, 3303u },
            }
        },
        {
            "coop_contract_debt",
            "coop_contract_debt",
            "Splata Dlugu: Eskadra Wilkow",
            "Zlecenie od Gwiezdnych Wilkow zerujace caly dlug po wygranej (symboliczny zwrot za amunicje).",
            "",
            4000,
            ContractKind::DebtRepayment,
            true,
            {
                { "Butcher_pir0",    "PirateAdmiral", -130.0f, 0.0f, 500.0f, 3401u },
                { "Tiger_pir0",      "PirateCaptain",  -70.0f, 0.0f, 490.0f, 3402u },
                { "Excalibur_pir0",  "PirateTough",    -15.0f, 0.0f, 510.0f, 3403u },
                { "Stormcrow_pir0",  "PirateTough",     40.0f, 0.0f, 510.0f, 3404u },
                { "Hammerhead_pir0", "PirateTough",     95.0f, 0.0f, 490.0f, 3405u },
                { "Raptor_pir0",     "PirateRookie",   150.0f, 0.0f, 470.0f, 3406u },
            }
        },
    };
    return kCatalog;
}

const ContractDefinition* FindContractById(const std::string& id) {
    for (const auto& c : GetContractCatalog()) {
        if (EqualsIgnoreCase(c.contractId, id)) {
            return &c;
        }
    }
    return nullptr;
}

bool IsContractAvailable(const ContractDefinition& contract,
                         bool hasActiveDebt,
                         const std::vector<std::string>& completedContracts) {
    if (hasActiveDebt) {
        return contract.kind == ContractKind::DebtRepayment;
    }
    if (contract.kind == ContractKind::DebtRepayment) {
        return false;
    }
    if (contract.kind == ContractKind::RecoveryEasy) {
        return true;
    }
    auto hasId = [&](const std::string& id) {
        for (const auto& c : completedContracts) {
            if (EqualsIgnoreCase(c, id)) return true;
        }
        return false;
    };
    if (!contract.prerequisiteContractId.empty() && !hasId(contract.prerequisiteContractId)) {
        return false;
    }
    if (!contract.repeatable && hasId(contract.contractId)) {
        return false;
    }
    return true;
}

} // namespace swmp
