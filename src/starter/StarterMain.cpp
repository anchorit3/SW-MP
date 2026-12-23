#include "GameProcess.h"
#include "ModData.h"
#include "Updater.h"

#include <Windows.h>
#include <cstring>
#include <string>

namespace {

constexpr const char* kTitle = "Star Wolves Multiplayer";
constexpr const char* kUpdatedFlag = "--updated";
constexpr const char* kNoUpdateVariable = "SW_MP_NO_UPDATE";

std::string ExeDirectory() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    std::string full(path);
    return full.substr(0, full.find_last_of("\\/") + 1);
}

bool FileExists(const std::string& path) {
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

int Fail(const std::string& message) {
    MessageBoxA(nullptr, message.c_str(), kTitle, MB_OK | MB_ICONERROR);
    return 1;
}

bool ShouldUpdate(const char* arguments) {
    return !std::strstr(arguments, kUpdatedFlag) && GetEnvironmentVariableA(kNoUpdateVariable, nullptr, 0) == 0;
}

bool Restart(const std::string& dir) {
    const std::string starter = dir + "sw_mp_starter.exe";
    std::string commandLine = "\"" + starter + "\" " + kUpdatedFlag;
    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessA(starter.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &startup, &info)) {
        return false;
    }
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return true;
}

}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR arguments, int) {
    const std::string dir = ExeDirectory();
    const std::string gameExe = dir + "StarWolves.exe";
    const std::string modDll = dir + "sw_mp.dll";

    if (!FileExists(gameExe)) {
        return Fail("StarWolves.exe was not found next to this program.\nCopy sw_mp_starter.exe into the Star Wolves folder.");
    }
    if (ShouldUpdate(arguments)) {
        const swmp::starter::UpdateReport report = swmp::starter::InstallUpdates(dir);
        if (!report.error.empty()) {
            const std::string message = report.error + "The game will start with the installed version.";
            MessageBoxA(nullptr, message.c_str(), kTitle, MB_OK | MB_ICONWARNING);
        }
        if (report.modReplaced) {
            return Restart(dir) ? 0 : Fail("The update is installed. Start sw_mp_starter.exe again.");
        }
    }
    if (!FileExists(modDll)) {
        return Fail("sw_mp.dll was not found next to this program.");
    }

    const swmp::starter::SyncResult sync = swmp::starter::SyncModData(dir + "mod_data", dir + "DATA");
    if (sync.failed > 0) {
        return Fail("Could not copy " + std::to_string(sync.failed) + " mod file(s) into the DATA folder.");
    }

    swmp::starter::GameProcess game;
    if (!swmp::starter::StartGame(gameExe, game)) {
        return Fail("Could not start StarWolves.exe.");
    }
    if (!swmp::starter::AttachMod(game, modDll)) {
        swmp::starter::Terminate(game);
        return Fail("Could not load sw_mp.dll into the game.");
    }
    swmp::starter::Release(game);
    return 0;
}
