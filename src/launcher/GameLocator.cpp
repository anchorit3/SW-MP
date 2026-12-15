#include "GameLocator.h"
#include "../core/Logger.h"

#include <commdlg.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace swmp {

namespace {

std::string NormalizeSlashes(std::string s) {
    if (s.empty()) return s;
    for (char& c : s) {
        if (c == '/') c = '\\';
    }
    // Wine / Proton Steam libraryfolders.vdf stores native Linux paths like /home/user/...
    if (s.size() >= 1 && s[0] == '\\' && (s.size() < 2 || s[1] != '\\')) {
        s = "Z:" + s;
    }
    return s;
}

std::string EnsureTrailingSlash(std::string dir) {
    if (!dir.empty() && dir.back() != '\\' && dir.back() != '/') {
        dir.push_back('\\');
    }
    return dir;
}

std::string ParentDirOf(const std::string& path) {
    const size_t pos = path.find_last_of("\\/");
    return (pos != std::string::npos) ? path.substr(0, pos + 1) : std::string();
}

bool FilesHaveIdenticalContent(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::ifstream fa(a, std::ios::binary);
    std::ifstream fb(b, std::ios::binary);
    if (!fa.is_open() || !fb.is_open()) {
        return false;
    }
    char bufA[16384];
    char bufB[16384];
    while (true) {
        fa.read(bufA, sizeof(bufA));
        fb.read(bufB, sizeof(bufB));
        const std::streamsize na = fa.gcount();
        const std::streamsize nb = fb.gcount();
        if (na != nb || (na > 0 && std::memcmp(bufA, bufB, static_cast<size_t>(na)) != 0)) {
            return false;
        }
        if (na == 0) {
            return fa.eof() && fb.eof();
        }
    }
}

std::string ResolveGameCandidate(const std::string& pathOrDir) {
    if (pathOrDir.empty()) return std::string();
    std::string norm = NormalizeAbsolutePath(pathOrDir);
    if (FileExistsPath(norm)) return norm;
    if (DirExistsPath(norm)) {
        const std::string exe = EnsureTrailingSlash(norm) + "StarWolves.exe";
        if (FileExistsPath(exe)) return NormalizeAbsolutePath(exe);
    }
    return std::string();
}

std::string ReadRegString(HKEY root, const char* subKey, const char* valueName) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExA(root, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return std::string();
    }
    char buf[1024] = {};
    DWORD type = 0;
    DWORD sz = sizeof(buf);
    const LSTATUS st = RegQueryValueExA(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz);
    RegCloseKey(hKey);
    if (st != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        return std::string();
    }
    buf[sizeof(buf) - 1] = '\0';
    return std::string(buf);
}

std::string UnescapeVdfString(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) {
            out.push_back(in[i + 1]);
            ++i;
        } else {
            out.push_back(in[i]);
        }
    }
    return out;
}

void AppendUniqueDir(std::vector<std::string>& list, const std::string& rawDir) {
    if (rawDir.empty()) return;
    std::string norm = NormalizeSlashes(rawDir);
    while (norm.size() > 3 && (norm.back() == '\\' || norm.back() == '/')) {
        norm.pop_back();
    }
    if (!DirExistsPath(norm)) return;
    for (const auto& existing : list) {
        if (_stricmp(existing.c_str(), norm.c_str()) == 0) return;
    }
    list.push_back(std::move(norm));
}

void ParseSteamLibraryFoldersVdf(const std::string& steamRoot, std::vector<std::string>& outLibs) {
    AppendUniqueDir(outLibs, steamRoot);
    const std::string vdfPath = EnsureTrailingSlash(steamRoot) + "steamapps\\libraryfolders.vdf";
    std::ifstream ifs(vdfPath, std::ios::binary);
    if (!ifs.is_open()) return;

    std::string line;
    while (std::getline(ifs, line)) {
        // Parse key-value pairs of form "path" "<dir>"
        std::vector<std::string> tokens;
        size_t pos = 0;
        while (pos < line.size()) {
            const size_t q1 = line.find('"', pos);
            if (q1 == std::string::npos) break;
            size_t q2 = q1 + 1;
            while (q2 < line.size()) {
                if (line[q2] == '\\' && q2 + 1 < line.size()) {
                    q2 += 2;
                    continue;
                }
                if (line[q2] == '"') break;
                ++q2;
            }
            if (q2 >= line.size()) break;
            tokens.push_back(UnescapeVdfString(line.substr(q1 + 1, q2 - q1 - 1)));
            pos = q2 + 1;
        }
        if (tokens.size() >= 2 && _stricmp(tokens[0].c_str(), "path") == 0) {
            AppendUniqueDir(outLibs, tokens[1]);
        }
    }
}

std::string CheckSteamRootsForGame(const std::vector<std::string>& steamRoots) {
    std::vector<std::string> libs;
    for (const auto& root : steamRoots) {
        ParseSteamLibraryFoldersVdf(root, libs);
    }
    for (const auto& lib : libs) {
        const std::string cand = EnsureTrailingSlash(lib) + "steamapps\\common\\Star Wolves\\StarWolves.exe";
        if (FileExistsPath(cand)) {
            return NormalizeAbsolutePath(cand);
        }
    }
    return std::string();
}

std::string GetIniPath(const std::string& exeDir) {
    return EnsureTrailingSlash(exeDir) + "sw_mp.ini";
}

std::wstring Utf8ToWideLocal(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (needed <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), needed);
    return out;
}

std::string WideToUtf8Local(const std::wstring& ws) {
    if (ws.empty()) return std::string();
    const int needed = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return std::string();
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), -1, out.data(), needed, nullptr, nullptr);
    return out;
}

} // namespace

bool IsRunningUnderWine() {
    static const bool s_underWine = []() {
        HMODULE ntdll = GetModuleHandleA("ntdll.dll");
        if (!ntdll) return false;
        return GetProcAddress(ntdll, "wine_get_version") != nullptr;
    }();
    return s_underWine;
}

bool FileExistsPath(const std::string& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesA(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExistsPath(const std::string& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesA(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

std::string NormalizeAbsolutePath(const std::string& path) {
    if (path.empty()) return std::string();
    std::string norm = NormalizeSlashes(path);
    char full[MAX_PATH] = {};
    const DWORD len = GetFullPathNameA(norm.c_str(), MAX_PATH, full, nullptr);
    if (len > 0 && len < MAX_PATH) {
        return std::string(full);
    }
    return norm;
}

std::string LoadGameExeFromIni(const std::string& exeDir) {
    const std::string ini = GetIniPath(exeDir);
    if (!FileExistsPath(ini)) return std::string();
    char buf[MAX_PATH] = {};
    GetPrivateProfileStringA("Paths", "GameExe", "", buf, MAX_PATH, ini.c_str());
    return std::string(buf);
}

bool SaveGameExeToIni(const std::string& exeDir, const std::string& gameExe) {
    const std::string ini = GetIniPath(exeDir);
    const std::string norm = NormalizeAbsolutePath(gameExe);
    return WritePrivateProfileStringA("Paths", "GameExe", norm.c_str(), ini.c_str()) != FALSE;
}

std::string DetectStarWolvesExe(const std::string& cliGameExe, const std::string& exeDir) {
    // 1. Explicit CLI --game override
    if (!cliGameExe.empty()) {
        std::string hit = ResolveGameCandidate(cliGameExe);
        if (!hit.empty()) return hit;
    }

    // 2. Persisted sw_mp.ini next to launcher
    {
        const std::string iniGame = LoadGameExeFromIni(exeDir);
        std::string hit = ResolveGameCandidate(iniGame);
        if (!hit.empty()) return hit;
    }

    // 3. Same folder / parent folder of sw_mp_launcher.exe
    {
        const std::string ed = EnsureTrailingSlash(exeDir);
        const std::string localCands[] = {
            ed + "StarWolves.exe",
            ed + "..\\StarWolves.exe",
        };
        for (const auto& c : localCands) {
            if (FileExistsPath(c)) return NormalizeAbsolutePath(c);
        }
    }

    // 4. Steam Registry + libraryfolders.vdf
    {
        std::vector<std::string> steamRoots;
        AppendUniqueDir(steamRoots, ReadRegString(HKEY_CURRENT_USER,  "Software\\Valve\\Steam",             "SteamPath"));
        AppendUniqueDir(steamRoots, ReadRegString(HKEY_LOCAL_MACHINE, "SOFTWARE\\Valve\\Steam",             "InstallPath"));
        AppendUniqueDir(steamRoots, ReadRegString(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Valve\\Steam", "InstallPath"));
        std::string hit = CheckSteamRootsForGame(steamRoots);
        if (!hit.empty()) return hit;
    }

    // 5. Common Windows / GOG / SteamLibrary locations across available drive letters
    {
        const DWORD drives = GetLogicalDrives();
        static constexpr const char* kRelCands[] = {
            "SteamLibrary\\steamapps\\common\\Star Wolves\\StarWolves.exe",
            "Program Files (x86)\\Steam\\steamapps\\common\\Star Wolves\\StarWolves.exe",
            "Program Files\\Steam\\steamapps\\common\\Star Wolves\\StarWolves.exe",
            "Steam\\steamapps\\common\\Star Wolves\\StarWolves.exe",
            "Games\\Star Wolves\\StarWolves.exe",
            "GOG Games\\Star Wolves\\StarWolves.exe",
            "Program Files (x86)\\GOG Galaxy\\Games\\Star Wolves\\StarWolves.exe",
            "Star Wolves\\StarWolves.exe",
        };
        for (int idx = 0; idx < 26; ++idx) {
            if (!(drives & (1u << idx))) continue;
            const char letter = static_cast<char>('A' + idx);
            if (letter == 'A' || letter == 'B') continue;
            const std::string root = std::string(1, letter) + ":\\";
            const UINT dtype = GetDriveTypeA(root.c_str());
            if (dtype != DRIVE_FIXED && dtype != DRIVE_REMOTE && dtype != DRIVE_REMOVABLE) continue;
            for (const char* rel : kRelCands) {
                const std::string cand = root + rel;
                if (FileExistsPath(cand)) return NormalizeAbsolutePath(cand);
            }
        }
    }

    // 6. Wine / Proton Linux paths mapped through Z:\home\<user>\...
    if (DirExistsPath("Z:\\home")) {
        std::vector<std::string> linuxSteamRoots;
        WIN32_FIND_DATAA fd{};
        HANDLE hFind = FindFirstFileA("Z:\\home\\*", &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (fd.cFileName[0] == '.') continue;
                const std::string home = std::string("Z:\\home\\") + fd.cFileName;
                AppendUniqueDir(linuxSteamRoots, home + "\\.local\\share\\Steam");
                AppendUniqueDir(linuxSteamRoots, home + "\\.steam\\steam");
                AppendUniqueDir(linuxSteamRoots, home + "\\.steam\\debian-installation");
                AppendUniqueDir(linuxSteamRoots, home + "\\.var\\app\\com.valvesoftware.Steam\\data\\Steam");
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
        std::string hit = CheckSteamRootsForGame(linuxSteamRoots);
        if (!hit.empty()) return hit;
    }

    return std::string();
}

std::string BrowseForStarWolvesExe(HWND owner, const std::string& initialPath) {
    wchar_t fileBuf[MAX_PATH] = L"StarWolves.exe";
    std::wstring initDirW;
    if (!initialPath.empty()) {
        const std::string dir = ParentDirOf(initialPath);
        if (!dir.empty() && DirExistsPath(dir)) {
            initDirW = Utf8ToWideLocal(dir);
        }
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"StarWolves.exe\0StarWolves.exe\0Executables (*.exe)\0*.exe\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = initDirW.empty() ? nullptr : initDirW.c_str();
    ofn.lpstrTitle = L"Select StarWolves.exe";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;

    if (!GetOpenFileNameW(&ofn)) {
        return std::string();
    }
    return NormalizeAbsolutePath(WideToUtf8Local(fileBuf));
}

ModInstallResult InstallModDataToGameDir(const std::string& exeDir, const std::string& gameExePath) {
    ModInstallResult res{};
    if (!FileExistsPath(gameExePath)) return res;

    namespace fs = std::filesystem;
    std::error_code ec;

    const std::string ed = EnsureTrailingSlash(exeDir);
    fs::path srcDir = fs::path(ed + "mod_data");
    if (!fs::is_directory(srcDir, ec)) {
        srcDir = fs::path(ed + "..\\mod_data");
    }
    if (!fs::is_directory(srcDir, ec)) {
        return res;
    }
    res.sourceFound = true;

    const std::string gameDir = ParentDirOf(NormalizeAbsolutePath(gameExePath));
    if (gameDir.empty()) return res;
    const fs::path dstRoot = fs::path(gameDir) / "DATA";

    for (fs::recursive_directory_iterator it(srcDir, fs::directory_options::skip_permission_denied, ec), end;
         it != end && !ec;
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path rel = fs::relative(it->path(), srcDir, ec);
        if (ec || rel.empty()) continue;

        const fs::path dst = dstRoot / rel;
        bool needCopy = !fs::exists(dst, ec);
        if (!needCopy) {
            const auto srcSize = fs::file_size(it->path(), ec);
            const auto dstSize = fs::file_size(dst, ec);
            if (ec || srcSize != dstSize || !FilesHaveIdenticalContent(it->path(), dst)) {
                needCopy = true;
            }
        }
        if (!needCopy) {
            ++res.skipped;
            continue;
        }

        fs::create_directories(dst.parent_path(), ec);
        if (fs::copy_file(it->path(), dst, fs::copy_options::overwrite_existing, ec)) {
            ++res.copied;
        } else {
            ++res.failed;
        }
    }

    if (res.copied > 0 || res.failed > 0) {
        MP_LOG_INFO("[MOD_DATA] Synced DATA\\ from %s (copied=%d, unchanged=%d, failed=%d)",
                    srcDir.string().c_str(), res.copied, res.skipped, res.failed);
    }
    return res;
}

} // namespace swmp
