#include "core/Logger.h"
#include "core/Version.h"
#include "hooks/MpHooks.h"
#include "net/MpSession.h"
#include "ui/LobbyWindow.h"

#include <Windows.h>
#include <atomic>
#include <cstring>

namespace {
HMODULE g_module = nullptr;
HANDLE  g_bootstrapThread = nullptr;
bool    g_headlessMode = false;
bool    g_menuMode = false;
std::atomic<bool> g_initialized{false};

bool ReadHeadlessEnvFlag() {
    char buf[16] = {};
    const DWORD n = GetEnvironmentVariableA("SW_MP_HEADLESS", buf, sizeof(buf));
    return (n > 0 && n < sizeof(buf) && std::strcmp(buf, "1") == 0);
}

DWORD WINAPI BootstrapThreadProc(LPVOID) {
    swmp::Logger::Init(g_module, swmp::LogLevel::Info);
    MP_LOG_INFO("=== StarWolvesMP %s Loaded (PID=%lu, headless=%d) ===",
                swmp::kSwMpVersion, GetCurrentProcessId(), g_headlessMode ? 1 : 0);

    swmp::MpSession::InitFromEnv();
    if (swmp::MpHooks::Install()) {
        MP_LOG_INFO("Engine hooks ready (SetPause + MainTick)");
    } else {
        MP_LOG_ERROR("Engine hooks failed; running network/lobby only");
    }
    char autoBoot[8] = {};
    const bool menuMode = GetEnvironmentVariableA("SW_MP_AUTOBOOT", autoBoot, sizeof(autoBoot)) > 0 &&
                          std::strcmp(autoBoot, "0") == 0;
    g_menuMode = menuMode;
    if (menuMode) {
        MP_LOG_INFO("[BOOT] Menu mode: in-game lobby only (no Win32 lobby window)");
    } else if (!g_headlessMode) {
        swmp::LobbyWindow::Start();
    } else {
        MP_LOG_INFO("[BOOT] Headless Match Mode active (no external lobby windows)");
    }
    g_initialized.store(true, std::memory_order_release);
    return 0;
}
} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_module = hModule;
        g_headlessMode = ReadHeadlessEnvFlag();
        g_bootstrapThread = CreateThread(nullptr, 0, BootstrapThreadProc, nullptr, 0, nullptr);
        if (!g_bootstrapThread) {
            BootstrapThreadProc(nullptr);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_bootstrapThread) {
            CloseHandle(g_bootstrapThread);
            g_bootstrapThread = nullptr;
        }
        if (g_initialized.exchange(false, std::memory_order_acq_rel)) {
            if (!g_headlessMode && !g_menuMode) {
                swmp::LobbyWindow::Stop();
            }
            swmp::MpSession::Shutdown();
            swmp::MpHooks::Uninstall();
            MP_LOG_INFO("=== StarWolvesMP Unloaded ===");
            swmp::Logger::Shutdown();
        }
    }
    return TRUE;
}
