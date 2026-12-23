#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

enum class ContractKind : uint8_t {
    Standard = 0,
    RecoveryEasy = 1,
    DebtRepayment = 2,
};

struct ContractEnemySpec {
    const char* hull;
    const char* pilotId;
    float x;
    float y;
    float z;
    uint32_t netId;
};

struct ContractRadioLine {
    const char* speakerPilotId;
    const char* message;
    int32_t durationSec;
};

struct ContractWaveSpec {
    const char* questTitle;
    const char* questDesc;
    std::vector<ContractRadioLine> onTriggerRadio;
    std::vector<ContractEnemySpec> enemies;
};

struct ContractDefinition {
    std::string contractId;
    std::string levelName;
    std::string title;
    std::string briefing;
    std::string prerequisiteContractId;
    int32_t rewardCreditsTotal = 0;
    ContractKind kind = ContractKind::Standard;
    bool repeatable = false;
    std::vector<ContractEnemySpec> enemies;
    std::vector<ContractRadioLine> openingRadio;
    std::vector<ContractWaveSpec> reinforcementWaves;
    const char* environmentFile = "GreenBlue.env";
    const char* sectorNamePl = "Korynt";
    const char* sectorNameEn = "Corinth";
};

const std::vector<ContractDefinition>& GetContractCatalog();

const ContractDefinition* FindContractById(const std::string& id);

bool IsContractAvailable(const ContractDefinition& contract,
                         bool hasActiveDebt,
                         const std::vector<std::string>& completedContracts);

size_t GetContractTotalWaveCount(const ContractDefinition& contract);

std::vector<const ContractDefinition*> GetAvailableContracts(
    bool hasActiveDebt,
    const std::vector<std::string>& completedContracts);

std::string ResolveSelectedContractId(
    bool hasActiveDebt,
    const std::vector<std::string>& completedContracts,
    const std::string& requestedId);

} // namespace swmp
