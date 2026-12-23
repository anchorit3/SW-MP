#pragma once

#include <cstdint>

namespace swmp::lobby {

constexpr int32_t kLobbyScreenId = 0x1C;

void ReopenAfterMatch();
void Tick();

bool CreateHooks();
void RemoveHooks();

}
