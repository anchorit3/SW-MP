#pragma once

#include <Windows.h>
#include <string>

namespace swmp {

struct ModInstallResult {
    bool sourceFound = false;
    int  copied      = 0;
    int  skipped     = 0;
    int  failed      = 0;
};

bool IsRunningUnderWine();
bool FileExistsPath(const std::string& path);
bool DirExistsPath(const std::string& path);
std::string NormalizeAbsolutePath(const std::string& path);

std::string LoadGameExeFromIni(const std::string& exeDir);
bool SaveGameExeToIni(const std::string& exeDir, const std::string& gameExe);

std::string DetectStarWolvesExe(const std::string& cliGameExe, const std::string& exeDir);
std::string BrowseForStarWolvesExe(HWND owner, const std::string& initialPath);

ModInstallResult InstallModDataToGameDir(const std::string& exeDir, const std::string& gameExePath);

} // namespace swmp
