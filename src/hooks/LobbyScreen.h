#pragma once

#include <cstdint>

namespace swmp::lobby {

constexpr int32_t kLobbyScreenId = 0x1C;
constexpr int32_t kMissionChatScreenId = 0x1D;

void ReopenAfterMatch();
bool IsMissionChatOpen();
bool ShouldIgnoreScreenPause();
void CloseMissionChatIfOpen();
void Tick();

bool CreateHooks();
void RemoveHooks();

}
