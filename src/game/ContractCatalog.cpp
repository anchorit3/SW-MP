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
            {
                { "Tiger_pir0",      "PirateCaptain", -120.0f, 0.0f, 480.0f, 3201u },
                { "Excalibur_pir0",  "PirateTough",    -60.0f, 0.0f, 500.0f, 3202u },
                { "Hammerhead_pir0", "PirateTough",      0.0f, 0.0f, 520.0f, 3203u },
                { "Stormcrow_pir0",  "PirateTough",     60.0f, 0.0f, 500.0f, 3204u },
                { "Raptor_pir0",     "PirateRookie",   120.0f, 0.0f, 480.0f, 3205u },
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

} // namespace swmp
