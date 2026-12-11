#include "ClientWindow.h"
#include "GameLocator.h"

#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

std::string GetExeDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string full(buf);
    const size_t slash = full.find_last_of("\\/");
    return (slash != std::string::npos) ? full.substr(0, slash + 1) : ".\\";
}

std::string WideToUtf8(const wchar_t* ws) {
    if (!ws || !ws[0]) return std::string();
    const int needed = WideCharToMultiByte(CP_ACP, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return std::string();
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_ACP, 0, ws, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    const std::string exeDir = GetExeDir();
    swmp::ClientLaunchOptions opts;
    opts.dllPath = swmp::NormalizeAbsolutePath(exeDir + "sw_mp.dll");
    std::string cliGameExe;

    int argc = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    if (argvW) {
        args.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            args.push_back(WideToUtf8(argvW[i]));
        }
        LocalFree(argvW);
    }

    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto nextArg = [&](std::string& dst) -> bool {
            if (i + 1 >= args.size()) return false;
            dst = args[++i];
            return true;
        };

        if (arg == "--game") {
            nextArg(cliGameExe);
        } else if (arg == "--dll") {
            std::string dllArg;
            if (nextArg(dllArg)) {
                opts.dllPath = swmp::NormalizeAbsolutePath(dllArg);
            }
        } else if (arg == "--browser") {
            opts.forceBrowser = true;
        } else if (arg == "--no-open") {
            opts.noOpenBrowser = true;
        } else if (arg == "--role") {
            nextArg(opts.autoRole);
        } else if (arg == "--name") {
            if (nextArg(opts.playerName)) {
                opts.hasCliName = true;
            }
        } else if (arg == "--ip") {
            if (nextArg(opts.targetIp)) {
                opts.hasCliIp = true;
            }
        } else if (arg == "--port") {
            std::string p;
            if (nextArg(p)) {
                opts.port = static_cast<uint16_t>(std::clamp(std::atoi(p.c_str()), 1024, 65535));
                opts.hasCliPort = true;
            }
        } else if (arg == "--delay") {
            std::string d;
            if (nextArg(d)) {
                opts.autoDelayMs = static_cast<uint32_t>(std::clamp(std::atoi(d.c_str()), 0, 30000));
            }
        } else if (arg == "--winpos") {
            std::string pos;
            if (nextArg(pos)) {
                const size_t comma = pos.find(',');
                if (comma != std::string::npos) {
                    opts.winX = std::atoi(pos.substr(0, comma).c_str());
                    opts.winY = std::atoi(pos.substr(comma + 1).c_str());
                }
            }
        }
    }

    opts.gameExe = swmp::DetectStarWolvesExe(cliGameExe, exeDir);

    return swmp::RunClientWindowApp(opts);
}
