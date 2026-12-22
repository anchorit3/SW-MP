#pragma once

#include <cstdint>

namespace swmp::lobby {

constexpr int32_t kLobbyScreenId = 0x1C;
constexpr int32_t kFleetScreenId = 0x1D;

struct ScreenDefinition {
    const char* scrPath;
    const char* windowName;
    void (*bind)(void* window);
    void (*update)();
};

const ScreenDefinition& FleetScreen();

void ReopenAfterMatch();
void Tick();

bool CreateHooks();
void RemoveHooks();

}
