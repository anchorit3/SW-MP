#pragma once

#include "../net/Protocol.h"
#include "HangarCatalog.h"

#include <cstdint>
#include <string>

namespace swmp {

struct LobbyProfile {
    std::string       playerName = "Player";
    std::string       targetIp = "127.0.0.1";
    uint16_t          port = 27015;
    uint32_t          budgetCredits = kDefaultBudgetCredits;
    ArenaPreset       mode = ArenaPreset::CoopCustomHangar;
    bool              hasCustomFleet = false;
    PlayerFleetConfig fleet{};
};

bool LoadLobbyProfile(const std::string& iniPath, LobbyProfile& profile);
bool SaveLobbyProfile(const std::string& iniPath, const LobbyProfile& profile);

}
