#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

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
    std::vector<ContractEnemySpec> enemies;
};

/// Returns the static catalog of playable co-op contracts.
const std::vector<ContractDefinition>& GetContractCatalog();

/// Finds a contract definition by contractId (case-insensitive), or returns nullptr.
const ContractDefinition* FindContractById(const std::string& id);

} // namespace swmp
