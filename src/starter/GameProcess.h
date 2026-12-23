#pragma once

#include <Windows.h>
#include <string>

namespace swmp::starter {

bool IsRunningUnderWine();
bool InjectDll(HANDLE process, const std::string& dllPath);

struct GameProcess {
    HANDLE process = nullptr;
    HANDLE thread = nullptr;
    bool suspended = false;
};

bool StartGame(const std::string& gameExe, GameProcess& out);
bool AttachMod(GameProcess& game, const std::string& dllPath);
void Release(GameProcess& game);
void Terminate(GameProcess& game);

}
