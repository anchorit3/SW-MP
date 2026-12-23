#pragma once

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
};

const std::vector<ContractDefinition>& GetContractCatalog();

const ContractDefinition* FindContractById(const std::string& id);

bool IsContractAvailable(const ContractDefinition& contract,
                         bool hasActiveDebt,
                         const std::vector<std::string>& completedContracts);

} // namespace swmp
