#pragma once

#include "../game/LobbyProfile.h"
#include "../net/MpSession.h"

#include <cstdint>
#include <string>

namespace swmp::lobby {

void LoadProfileOnce();
void SaveProfile();

const LobbyProfile& Profile();
void SetConnectionFields(const std::string& name, const std::string& ip, uint16_t port);
void SetMatchRules(uint32_t budgetCredits, ArenaPreset mode);

fleet::Holdings CurrentHoldings();
uint32_t SpentCredits();
void ApplyHoldings(const fleet::Holdings& holdings);
void ResetToStarterFleet();
void KeepStarterFleetInSync(const SessionSnapshot& session);

bool CanChangeRules(const SessionSnapshot& session);
bool IsOverBudget(const SessionSnapshot& session);
bool HasVersionMismatch(const SessionSnapshot& session);

}
