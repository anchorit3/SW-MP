#include "GameProcess.h"

namespace swmp::starter {

namespace {

constexpr DWORD kInjectTimeoutMs = 15000;
constexpr DWORD kWineIdleTimeoutMs = 4000;
constexpr DWORD kWineSettleMs = 300;

std::string ParentDir(const std::string& path) {
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

void ConfigureMenuEnvironment() {
    SetEnvironmentVariableA("SW_MP_HEADLESS", nullptr);
    SetEnvironmentVariableA("SW_MP_MATCH_FILE", nullptr);
    SetEnvironmentVariableA("SW_MP_AUTO", nullptr);
    SetEnvironmentVariableA("SW_MP_AUTOBOOT", "0");
}

}

bool IsRunningUnderWine() {
    const HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

bool InjectDll(HANDLE process, const std::string& dllPath) {
    const size_t length = dllPath.size() + 1;
    void* remotePath = VirtualAllocEx(process, nullptr, length, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remotePath) return false;

    SIZE_T written = 0;
    const bool copied = WriteProcessMemory(process, remotePath, dllPath.c_str(), length, &written) && written == length;
    const auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"));
    HANDLE loader = (copied && loadLibrary)
        ? CreateRemoteThread(process, nullptr, 0, loadLibrary, remotePath, 0, nullptr)
        : nullptr;
    if (!loader) {
        VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
        return false;
    }

    if (WaitForSingleObject(loader, kInjectTimeoutMs) != WAIT_OBJECT_0) {
        CloseHandle(loader);
        return false;
    }

    DWORD loadedModule = 0;
    const bool gotResult = GetExitCodeThread(loader, &loadedModule) != 0;
    CloseHandle(loader);
    VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
    return gotResult && loadedModule != 0 && loadedModule != STILL_ACTIVE;
}

bool StartGame(const std::string& gameExe, GameProcess& out) {
    ConfigureMenuEnvironment();

    std::string commandLine = "\"" + gameExe + "\"";
    const std::string workDir = ParentDir(gameExe);
    out.suspended = !IsRunningUnderWine();

    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    const DWORD flags = out.suspended ? CREATE_SUSPENDED : 0;
    if (!CreateProcessA(gameExe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, flags, nullptr,
                        workDir.c_str(), &startup, &info)) {
        return false;
    }
    out.process = info.hProcess;
    out.thread = info.hThread;
    return true;
}

bool AttachMod(GameProcess& game, const std::string& dllPath) {
    if (!game.suspended) {
        WaitForInputIdle(game.process, kWineIdleTimeoutMs);
        Sleep(kWineSettleMs);
        if (WaitForSingleObject(game.process, 0) != WAIT_TIMEOUT) return false;
    }
    if (!InjectDll(game.process, dllPath)) return false;
    if (game.suspended) ResumeThread(game.thread);
    return true;
}

void Release(GameProcess& game) {
    if (game.thread) CloseHandle(game.thread);
    if (game.process) CloseHandle(game.process);
    game = GameProcess{};
}

void Terminate(GameProcess& game) {
    if (game.process) TerminateProcess(game.process, 1);
    Release(game);
}

}
