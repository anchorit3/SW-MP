#pragma once

#include <cstdint>
#include <string>

namespace swmp {

struct ClientLaunchOptions {
    std::string gameExe;
    std::string dllPath;
    std::string autoRole;   // "", "host", or "join"
    std::string playerName = "Player";
    std::string targetIp   = "127.0.0.1";
    uint16_t    port       = 27015;
    int         winX       = 40;
    int         winY       = 40;
    uint32_t    autoDelayMs = 1200;
    bool        forceBrowser = false;
    bool        noOpenBrowser = false;
};

int RunClientWindowApp(const ClientLaunchOptions& opts);

// Starts StarWolves.exe with sw_mp.dll injected and returns immediately; the
// player reaches multiplayer through the "Multiplayer" item of the in-game main
// menu (no web/Win32 launcher UI). Returns 0 on success.
int RunMenuLaunch(const ClientLaunchOptions& opts);

} // namespace swmp
