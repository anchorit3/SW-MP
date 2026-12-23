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
            },
            {
                { "NAVYAce", "Kontrakt spłaty długu aktywny. Rozbijcie eskadrę piratów, a dług wobec Gwiezdnych Wilków zostanie wyzerowany.", 6 },
                { "BasePilot", "Przyjęto. Obie bazy wchodzą w strefę ognia — nie zostawiajcie nikogo w kapsule.", 5 },
            },
            {},
            "Red.env",
            "Czerwona Rubież",
            "Red Frontier"
        },
        {
            "coop_contract_03",
            "coop_contract_03",
            "Zasadzka na Konwój Korporacji",
            "Przechwyć uzbrojony konwój syndykatu w sektorze Syriusz i odeprzyj jego posiłki.",
            "coop_contract_02",
            75000,
            ContractKind::Standard,
            false,
            {
                { "Excalibur_ino0",  "PatrolOfficer", -100.0f, 0.0f, 450.0f, 3501u },
                { "Naginata_pir0",   "PirateTough",    -35.0f, 0.0f, 470.0f, 3502u },
                { "Stormcrow_pir0",  "PirateTough",     35.0f, 0.0f, 470.0f, 3503u },
                { "Hammerhead_pir0", "PirateRookie",   100.0f, 0.0f, 450.0f, 3504u },
            },
            {
                { "BasePilot", "Syriusz na radarach. Pierwsza eskorta konwoju jest przed nami.", 5 },
                { "PirateCaptain", "Nikt nie przejmie tego ładunku! Nadchodzi wsparcie korporacji!", 6 },
            },
            {
                {
                    "Zasadzka: Posiłki Korporacji",
                    "Zniszcz eskadrę wsparcia, która wyskoczyła z portalu.",
                    {
                        { "BasePilot", "Uwaga! Nowe sygnatury przy portalu — druga fala wsparcia!", 6 },
                    },
                    {
                        { "Tiger_ino0",   "NAVYOfficer",   -110.0f, 0.0f, 520.0f, 3511u },
                        { "EvilEye_pir0", "PirateCaptain",  -40.0f, 0.0f, 540.0f, 3512u },
                        { "Raptor_pir0",  "PirateTough",     40.0f, 0.0f, 540.0f, 3513u },
                        { "Bident_pir0",  "PirateTough",    110.0f, 0.0f, 520.0f, 3514u },
                    }
                }
            },
            "Blue.env",
            "Sektor Syriusz",
            "Sirius Sector"
        },
        {
            "coop_contract_04",
            "coop_contract_04",
            "Zlecenie Wilków: Gniazdo Berserkerów",
            "Patron z Gwiezdnych Wilków prosi o oczyszczenie pasa popiołów z ciężkiej bandy piratów.",
            "coop_contract_03",
            110000,
            ContractKind::Standard,
            false,
            {
                { "Tiger_pir0",     "PirateCaptain", -120.0f, 0.0f, 470.0f, 3601u },
                { "EvilEye_pir0",   "PirateTough",    -40.0f, 0.0f, 490.0f, 3602u },
                { "Bident_pir0",    "PirateTough",     40.0f, 0.0f, 490.0f, 3603u },
                { "Stormcrow_pir0", "PirateRookie",   120.0f, 0.0f, 470.0f, 3604u },
            },
            {
                { "NAVYAce", "Tutaj patron Gwiezdnych Wilków. W pasie popiołów wykryliśmy gniazdo ciężkich rajderów.", 6 },
                { "Hero", "Wchodzimy razem z drugą bazą. Pilnujemy skrzydeł i kapsuł.", 5 },
            },
            {
                {
                    "Gniazdo: Fala Główna",
                    "Pokonaj ciężkie jednostki dowodzenia piratów.",
                    {
                        { "PirateAdmiral", "To była tylko przynęta! Rozbić ich statki-bazy!", 6 },
                    },
                    {
                        { "Butcher_pir0",   "PirateAdmiral", -130.0f, 0.0f, 530.0f, 3611u },
                        { "Tiger_pir0",     "PirateCaptain",  -65.0f, 0.0f, 550.0f, 3612u },
                        { "Trident_pir0",   "PirateTough",      0.0f, 0.0f, 560.0f, 3613u },
                        { "Excalibur_pir0", "PirateTough",     65.0f, 0.0f, 550.0f, 3614u },
                        { "Raptor_pir0",    "PirateRookie",   130.0f, 0.0f, 530.0f, 3615u },
                    }
                }
            },
            "DarkOrange.env",
            "Pas Popiołów",
            "Ash Belt"
        },
        {
            "coop_contract_05",
            "coop_contract_05",
            "Echo Gwiezdnego Młota",
            "Tajemniczy sygnał z Rubieży Prekursorów przyciągnął trzy fale wrogich eskadr.",
            "coop_contract_04",
            160000,
            ContractKind::Standard,
            false,
            {
                { "Tiger_pir0",   "PirateCaptain", -120.0f, 0.0f, 470.0f, 3701u },
                { "Trident_pir0", "PirateTough",    -40.0f, 0.0f, 490.0f, 3702u },
                { "EvilEye_pir0", "PirateTough",     40.0f, 0.0f, 490.0f, 3703u },
                { "Bident_pir0",  "PirateTough",    120.0f, 0.0f, 470.0f, 3704u },
            },
            {
                { "NAVYAce", "Po aktywacji Gwiezdnego Młota w tym sektorze odezwało się echo Prekursorów.", 6 },
                { "BasePilot", "Odbieramy trzy grupy uderzeniowe. Utrzymać szyk i osłaniać obie bazy!", 6 },
            },
            {
                {
                    "Echo: Druga Fala",
                    "Odeprzyj połączony atak syndykatu i najemników.",
                    {
                        { "BasePilot", "Pierwsza fala padła, ale z portalu wychodzi ciężki oddział uderzeniowy!", 6 },
                    },
                    {
                        { "Butcher_pir0", "PirateAdmiral", -110.0f, 0.0f, 530.0f, 3711u },
                        { "Tiger_ino0",   "NAVYOfficer",    -35.0f, 0.0f, 550.0f, 3712u },
                        { "Trident_ino0", "NAVYOfficer",     35.0f, 0.0f, 550.0f, 3713u },
                        { "EvilEye_pir0", "PirateCaptain",  110.0f, 0.0f, 530.0f, 3714u },
                    }
                },
                {
                    "Echo: Finalna Eskadra",
                    "Zniszcz ostatnią falę strażników sygnału Prekursorów.",
                    {
                        { "NAVYAce", "Ostatnia fala! Wyeliminujcie dowódców i zakończcie ten kontrakt!", 6 },
                    },
                    {
                        { "Butcher_pir0", "PirateAdmiral", -140.0f, 0.0f, 560.0f, 3721u },
                        { "Butcher_pir0", "PirateAdmiral",  -70.0f, 0.0f, 580.0f, 3722u },
                        { "Trident_pir0", "PirateCaptain",    0.0f, 0.0f, 590.0f, 3723u },
                        { "Tiger_pir0",   "PirateTough",     70.0f, 0.0f, 580.0f, 3724u },
                        { "Bident_pir0",  "PirateTough",    140.0f, 0.0f, 560.0f, 3725u },
                    }
                }
            },
            "Red.env",
            "Rubież Prekursorów",
            "Precursor Fringe"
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

size_t GetContractTotalWaveCount(const ContractDefinition& contract) {
    return 1u + contract.reinforcementWaves.size();
}

std::vector<const ContractDefinition*> GetAvailableContracts(
    bool hasActiveDebt,
    const std::vector<std::string>& completedContracts) {
    std::vector<const ContractDefinition*> out;
    for (const auto& c : GetContractCatalog()) {
        if (IsContractAvailable(c, hasActiveDebt, completedContracts)) {
            out.push_back(&c);
        }
    }
    return out;
}

std::string ResolveSelectedContractId(
    bool hasActiveDebt,
    const std::vector<std::string>& completedContracts,
    const std::string& requestedId) {
    const auto avail = GetAvailableContracts(hasActiveDebt, completedContracts);
    if (avail.empty()) {
        return {};
    }
    if (!requestedId.empty()) {
        for (const auto* c : avail) {
            if (EqualsIgnoreCase(c->contractId, requestedId)) {
                return c->contractId;
            }
        }
    }
    return avail.front()->contractId;
}

} // namespace swmp
