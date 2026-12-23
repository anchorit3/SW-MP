#include "Updater.h"

#include "../core/Version.h"
#include "Download.h"
#include "Package.h"
#include "ProgressWindow.h"
#include "ReleaseFeed.h"

#include <Windows.h>

#include <fstream>

#ifndef SW_MP_RELEASE_API
#define SW_MP_RELEASE_API "https://api.github.com/repos/"
#endif

namespace swmp::starter {

namespace {

constexpr const char* kDx12VersionFile = "sw_dx12_version.txt";

struct Product {
    std::string  name;
    std::string  repository;
    std::string  installedVersion;
    PackageRules rules;
};

class UpdateLock {
public:
    UpdateLock() : m_mutex(CreateMutexA(nullptr, FALSE, "SwMpUpdate")) {
        if (m_mutex) WaitForSingleObject(m_mutex, INFINITE);
    }
    ~UpdateLock() {
        if (!m_mutex) return;
        ReleaseMutex(m_mutex);
        CloseHandle(m_mutex);
    }
    UpdateLock(const UpdateLock&) = delete;
    UpdateLock& operator=(const UpdateLock&) = delete;

private:
    HANDLE m_mutex;
};

std::string ReadFirstLine(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    return line;
}

std::optional<Release> FindUpdate(const Product& product, ProgressWindow& window) {
    window.ShowMessage("Checking for updates of " + product.name + "...");
    Bytes body;
    if (!Download(SW_MP_RELEASE_API + product.repository + "/releases/latest", body)) return std::nullopt;
    const auto release = ParseRelease(std::string(body.begin(), body.end()));
    return release && IsNewer(release->tag, product.installedVersion) ? release : std::nullopt;
}

bool Install(const Product& product, const Release& release, const std::string& gameDir, ProgressWindow& window,
             std::string& error) {
    const std::string title = product.name + " " + release.tag;
    window.ShowMessage("Downloading " + title + "...");
    Bytes zip;
    std::string reason = "the download failed";
    if (Download(release.zipUrl, zip, [&window](int percent) { window.SetPercent(percent); }) &&
        InstallPackage(zip, gameDir, product.rules, reason)) {
        return true;
    }
    error += "Could not update to " + title + ": " + reason + ".\n";
    return false;
}

}

UpdateReport InstallUpdates(const std::string& gameDir) {
    const UpdateLock lock;
    RemoveReplacedFiles(gameDir);
    ProgressWindow window;
    UpdateReport report;

    const std::string dx12VersionPath = gameDir + kDx12VersionFile;
    const Product dx12{"StarWolvesDX11", kDx12GitHubRepo, ReadFirstLine(dx12VersionPath), {{"d3d9.dll"}, "sw_dx11.ini"}};
    if (!dx12.installedVersion.empty()) {
        const auto release = FindUpdate(dx12, window);
        if (release && Install(dx12, *release, gameDir, window, report.error)) {
            std::ofstream(dx12VersionPath, std::ios::trunc) << release->tag;
        }
    }

    const Product mod{"SW-MP", kSwMpGitHubRepo, kSwMpVersion, {{"sw_mp_starter.exe", "sw_mp.dll"}, "sw_mp.ini"}};
    const auto release = FindUpdate(mod, window);
    report.modReplaced = release && Install(mod, *release, gameDir, window, report.error);
    return report;
}

}
