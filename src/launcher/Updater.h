#pragma once

#include <functional>
#include <string>

namespace swmp {

struct UpdateSnapshot {
    bool        checking        = false;
    bool        checked         = false;

    std::string localSwMp;
    std::string latestSwMp;
    std::string swMpZipUrl;
    bool        swMpUpdateAvail = false;

    std::string localDx12       = "none"; // "none", "legacy", or "vX.Y.Z"
    std::string latestDx12;
    std::string dx12ZipUrl;
    bool        dx12UpdateAvail = false;

    std::string busyTarget;               // "", "swmp", or "dx12"
    int         progressPct     = 0;
    std::string statusText;
    std::string errorText;
    bool        restartPending  = false;
};

namespace Updater {

int CompareSemver(const std::string& a, const std::string& b);
std::string DetectLocalDx12Version(const std::string& gameExePath);
void CleanupOldUpdateFiles(const std::string& exeDir);

void Init(const std::string& exeDir,
          const std::string& gameExePath,
          std::function<void()> onStateChanged);
void Shutdown();

void RefreshLocalDx12(const std::string& gameExePath);
void CheckForUpdatesAsync();
bool StartUpdateSwMpAsync(bool preserveBrowserFlag, std::function<void()> onRequestRestart);
bool StartUpdateDx12Async(const std::string& gameExePath, std::function<void()> onCompleted);

UpdateSnapshot GetSnapshot();

} // namespace Updater
} // namespace swmp
