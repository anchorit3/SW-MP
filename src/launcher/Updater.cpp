#include "Updater.h"
#include "GameLocator.h"
#include "../core/Logger.h"
#include "../core/Version.h"

#include <windows.h>
#include <winhttp.h>
#include <miniz.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

namespace swmp {
namespace Updater {
namespace {

namespace fs = std::filesystem;

std::mutex            g_updMutex;
UpdateSnapshot        g_snap{};
std::string           g_exeDir;
std::string           g_gameExePath;
std::function<void()> g_onStateChanged;
std::thread           g_worker;
std::atomic<bool>     g_workerBusy{false};
std::atomic<bool>     g_cancel{false};

std::string ToLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::wstring Utf8ToWideUpd(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

std::string EnsureSlash(std::string d) {
    if (!d.empty() && d.back() != '\\' && d.back() != '/') d.push_back('\\');
    return d;
}

std::string ParentDir(const std::string& path) {
    const size_t pos = path.find_last_of("\\/");
    return (pos != std::string::npos) ? path.substr(0, pos) : std::string();
}

void NotifyChanged() {
    std::function<void()> cb;
    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        cb = g_onStateChanged;
    }
    if (cb) cb();
}

void RecomputeAvailLocked() {
    g_snap.localSwMp = kSwMpVersion;
    g_snap.swMpUpdateAvail = !g_snap.latestSwMp.empty() && !g_snap.swMpZipUrl.empty() &&
                             (CompareSemver(g_snap.localSwMp, g_snap.latestSwMp) < 0);

    if (g_snap.localDx12 == "none" || g_snap.localDx12.empty()) {
        g_snap.dx12UpdateAvail = false;
    } else if (g_snap.localDx12 == "legacy") {
        g_snap.dx12UpdateAvail = !g_snap.latestDx12.empty() && !g_snap.dx12ZipUrl.empty();
    } else {
        g_snap.dx12UpdateAvail = !g_snap.latestDx12.empty() && !g_snap.dx12ZipUrl.empty() &&
                                 (CompareSemver(g_snap.localDx12, g_snap.latestDx12) < 0);
    }
}

void JoinFinishedWorker() {
    if (g_worker.joinable()) {
        g_worker.join();
    }
}

bool HttpGetBytes(const std::string& url,
                  std::vector<uint8_t>& outBody,
                  std::string& outErr,
                  const std::function<void(int)>& onProgress = nullptr) {
    outBody.clear();
    outErr.clear();

    const std::wstring wurl = Utf8ToWideUpd(url);
    URL_COMPONENTS uc{};
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = sizeof(host) / sizeof(host[0]);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = sizeof(path) / sizeof(path[0]);

    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        outErr = "Invalid URL";
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"StarWolvesMP-Updater/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS,
                                     0);
    if (!hSession) {
        outErr = "WinHttpOpen failed";
        return false;
    }

    WinHttpSetTimeouts(hSession, 10000, 15000, 15000, 60000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        outErr = "WinHttpConnect failed";
        WinHttpCloseHandle(hSession);
        return false;
    }

    const DWORD reqFlags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect,
                                        L"GET",
                                        path[0] ? path : L"/",
                                        nullptr,
                                        WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        reqFlags);
    if (!hReq) {
        outErr = "WinHttpOpenRequest failed";
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
    BOOL ok = WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (ok) ok = WinHttpReceiveResponse(hReq, nullptr);
    if (!ok) {
        char buf[96] = {};
        std::snprintf(buf, sizeof(buf), "HTTP request failed (err=%lu)", GetLastError());
        outErr = buf;
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD status = 0;
    DWORD statusSz = sizeof(status);
    WinHttpQueryHeaders(hReq,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        &status,
                        &statusSz,
                        WINHTTP_NO_HEADER_INDEX);
    if (status < 200 || status >= 300) {
        char buf[64] = {};
        std::snprintf(buf, sizeof(buf), "HTTP %lu", status);
        outErr = buf;
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    wchar_t lenBuf[32] = {};
    DWORD lenBufSz = sizeof(lenBuf);
    uint64_t totalExpected = 0;
    if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            lenBuf, &lenBufSz, WINHTTP_NO_HEADER_INDEX)) {
        totalExpected = std::wcstoull(lenBuf, nullptr, 10);
    }
    if (totalExpected > 0 && totalExpected <= 134217728ull) {
        outBody.reserve(static_cast<size_t>(totalExpected));
    }

    constexpr size_t kMaxBytes = 134217728u; // 128 MB hard safety cap
    DWORD avail = 0;
    while (!g_cancel.load() && WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        if (outBody.size() + avail > kMaxBytes) {
            outErr = "Download exceeds size limit";
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }
        const size_t oldSz = outBody.size();
        outBody.resize(oldSz + avail);
        DWORD readBytes = 0;
        if (!WinHttpReadData(hReq, outBody.data() + oldSz, avail, &readBytes)) {
            outErr = "WinHttpReadData failed";
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }
        outBody.resize(oldSz + readBytes);
        if (onProgress && totalExpected > 0) {
            const int pct = static_cast<int>(std::min<uint64_t>(75ull, 5ull + (outBody.size() * 70ull) / totalExpected));
            onProgress(pct);
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (g_cancel.load()) {
        outErr = "Cancelled";
        return false;
    }
    return true;
}

bool ExtractJsonStringValue(const std::string& json, size_t startPos, std::string& outVal) {
    size_t i = startPos;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == ':' || json[i] == '\r' || json[i] == '\n')) {
        ++i;
    }
    if (i >= json.size() || json[i] != '"') return false;
    ++i;
    outVal.clear();
    while (i < json.size()) {
        const char c = json[i++];
        if (c == '"') return true;
        if (c == '\\' && i < json.size()) {
            const char esc = json[i++];
            outVal.push_back(esc);
        } else {
            outVal.push_back(c);
        }
    }
    return false;
}

bool FetchLatestGitHubRelease(const char* repo, std::string& outTag, std::string& outZipUrl, std::string& outErr) {
    outTag.clear();
    outZipUrl.clear();
    const std::string url = std::string("https://api.github.com/repos/") + repo + "/releases/latest";
    std::vector<uint8_t> body;
    if (!HttpGetBytes(url, body, outErr)) {
        return false;
    }
    const std::string json(reinterpret_cast<const char*>(body.data()), body.size());

    const size_t tagPos = json.find("\"tag_name\"");
    if (tagPos != std::string::npos) {
        ExtractJsonStringValue(json, tagPos + 10, outTag);
    }

    size_t pos = 0;
    while (true) {
        const size_t urlKey = json.find("\"browser_download_url\"", pos);
        if (urlKey == std::string::npos) break;
        std::string candidate;
        if (ExtractJsonStringValue(json, urlKey + 22, candidate)) {
            const std::string low = ToLower(candidate);
            if (low.size() > 4 && low.compare(low.size() - 4, 4, ".zip") == 0) {
                outZipUrl = candidate;
                break;
            }
            if (outZipUrl.empty()) {
                outZipUrl = candidate;
            }
        }
        pos = urlKey + 22;
    }

    if (outTag.empty()) {
        outErr = "Missing tag_name in GitHub response";
        return false;
    }
    return true;
}

std::string NormalizeZipRelPath(const char* rawName) {
    if (!rawName) return std::string();
    std::string s(rawName);
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    while (!s.empty() && s.front() == '/') s.erase(0, 1);
    if (s.empty() || s.find("..") != std::string::npos || s.find(':') != std::string::npos) {
        return std::string();
    }
    return s;
}

bool WriteExtractedFileSafe(const fs::path& dstPath, const void* data, size_t size) {
    std::error_code ec;
    fs::create_directories(dstPath.parent_path(), ec);

    const std::string dstStr = dstPath.string();
    FILE* f = std::fopen(dstStr.c_str(), "wb");
    if (!f) {
        // Running binaries (e.g. sw_mp_launcher.exe / WebView2Loader.dll) cannot be overwritten in-place,
        // but Windows allows renaming them to *.old while running!
        const std::string oldStr = dstStr + ".old";
        DeleteFileA(oldStr.c_str());
        if (MoveFileExA(dstStr.c_str(), oldStr.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            f = std::fopen(dstStr.c_str(), "wb");
        }
    }
    if (!f) return false;
    const size_t written = size > 0 ? std::fwrite(data, 1, size, f) : 0;
    std::fclose(f);
    return written == size;
}

void UpdateProgress(const std::string& target, int pct, const std::string& status) {
    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        g_snap.busyTarget = target;
        g_snap.progressPct = pct;
        g_snap.statusText = status;
    }
    NotifyChanged();
}

} // namespace

int CompareSemver(const std::string& a, const std::string& b) {
    auto parseVer = [](const std::string& s, int out[3]) -> bool {
        out[0] = out[1] = out[2] = 0;
        size_t i = 0;
        while (i < s.size() && (s[i] == 'v' || s[i] == 'V' || s[i] == ' ')) ++i;
        int part = 0;
        bool anyDigit = false;
        while (i < s.size() && part < 3) {
            if (std::isdigit(static_cast<unsigned char>(s[i]))) {
                anyDigit = true;
                out[part] = out[part] * 10 + (s[i] - '0');
                ++i;
            } else if (s[i] == '.') {
                ++part;
                ++i;
            } else {
                break;
            }
        }
        return anyDigit;
    };

    int va[3]{}, vb[3]{};
    const bool okA = parseVer(a, va);
    const bool okB = parseVer(b, vb);
    if (!okA && !okB) return 0;
    if (!okA) return -1;
    if (!okB) return 1;
    for (int k = 0; k < 3; ++k) {
        if (va[k] < vb[k]) return -1;
        if (va[k] > vb[k]) return 1;
    }
    return 0;
}

std::string DetectLocalDx12Version(const std::string& gameExePath) {
    if (!FileExistsPath(gameExePath)) return "none";
    const std::string gameDir = EnsureSlash(ParentDir(NormalizeAbsolutePath(gameExePath)));
    if (gameDir.empty()) return "none";

    if (!FileExistsPath(gameDir + "d3d9.dll")) {
        return "none";
    }

    const std::string verFile = gameDir + "sw_dx12_version.txt";
    if (FileExistsPath(verFile)) {
        std::ifstream ifs(verFile);
        if (ifs.is_open()) {
            std::string line;
            std::getline(ifs, line);
            line = Trim(line);
            if (!line.empty()) return line;
        }
    }

    if (FileExistsPath(gameDir + "dx12_host64\\sw_dx12_host64.exe") ||
        FileExistsPath(gameDir + "sw_dx11.ini")) {
        return "legacy";
    }
    return "none";
}

void CleanupOldUpdateFiles(const std::string& exeDir) {
    std::error_code ec;
    const fs::path dir(EnsureSlash(exeDir));
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = ToLower(entry.path().filename().string());
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".old") == 0) {
            fs::remove(entry.path(), ec);
        }
    }
}

void Init(const std::string& exeDir,
          const std::string& gameExePath,
          std::function<void()> onStateChanged) {
    g_cancel.store(false);
    std::lock_guard<std::mutex> lock(g_updMutex);
    g_exeDir = EnsureSlash(exeDir);
    g_gameExePath = gameExePath;
    g_onStateChanged = std::move(onStateChanged);
    g_snap = UpdateSnapshot{};
    g_snap.localSwMp = kSwMpVersion;
    g_snap.localDx12 = DetectLocalDx12Version(gameExePath);
}

void Shutdown() {
    g_cancel.store(true);
    JoinFinishedWorker();
    std::lock_guard<std::mutex> lock(g_updMutex);
    g_onStateChanged = nullptr;
}

void RefreshLocalDx12(const std::string& gameExePath) {
    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        g_gameExePath = gameExePath;
        g_snap.localDx12 = DetectLocalDx12Version(gameExePath);
        RecomputeAvailLocked();
    }
    NotifyChanged();
}

void CheckForUpdatesAsync() {
    if (g_workerBusy.exchange(true)) return;
    JoinFinishedWorker();

    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        g_snap.checking = true;
        g_snap.errorText.clear();
        g_snap.statusText = "Checking GitHub releases...";
    }
    NotifyChanged();

    g_worker = std::thread([]() {
        std::string swTag, swUrl, swErr;
        std::string dxTag, dxUrl, dxErr;
        const bool swOk = FetchLatestGitHubRelease(kSwMpGitHubRepo, swTag, swUrl, swErr);
        const bool dxOk = FetchLatestGitHubRelease(kDx12GitHubRepo, dxTag, dxUrl, dxErr);

        std::string localDxCopy;
        {
            std::lock_guard<std::mutex> lock(g_updMutex);
            g_snap.checking = false;
            g_snap.checked = true;
            if (swOk) {
                g_snap.latestSwMp = swTag;
                g_snap.swMpZipUrl = swUrl;
            }
            if (dxOk) {
                g_snap.latestDx12 = dxTag;
                g_snap.dx12ZipUrl = dxUrl;
            }
            if (!swOk && !dxOk) {
                g_snap.errorText = !swErr.empty() ? swErr : dxErr;
                g_snap.statusText.clear();
            } else {
                g_snap.errorText.clear();
                g_snap.statusText.clear();
            }
            RecomputeAvailLocked();
            localDxCopy = g_snap.localDx12;
        }
        MP_LOG_INFO("[UPDATER] GitHub check: SW-MP local=%s latest=%s, DX12 local=%s latest=%s",
                    kSwMpVersion,
                    swOk ? swTag.c_str() : swErr.c_str(),
                    localDxCopy.c_str(),
                    dxOk ? dxTag.c_str() : dxErr.c_str());
        g_workerBusy.store(false);
        NotifyChanged();
    });
}

bool StartUpdateSwMpAsync(bool preserveBrowserFlag, std::function<void()> onRequestRestart) {
    std::string zipUrl, tag, exeDir, gameExe;
    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        zipUrl = g_snap.swMpZipUrl;
        tag = g_snap.latestSwMp;
        exeDir = g_exeDir;
        gameExe = g_gameExePath;
    }
    if (zipUrl.empty() || exeDir.empty()) return false;
    if (g_workerBusy.exchange(true)) return false;
    JoinFinishedWorker();

    UpdateProgress("swmp", 2, "Downloading SW-MP " + tag + "...");

    g_worker = std::thread([zipUrl, tag, exeDir, gameExe, preserveBrowserFlag, onRequestRestart]() {
        std::vector<uint8_t> zipBytes;
        std::string err;
        if (!HttpGetBytes(zipUrl, zipBytes, err, [](int pct) {
                UpdateProgress("swmp", pct, "Downloading SW-MP...");
            })) {
            MP_LOG_ERROR("[UPDATER] SW-MP download failed: %s", err.c_str());
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "SW-MP download failed: " + err;
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        UpdateProgress("swmp", 78, "Verifying archive...");
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_mem(&zip, zipBytes.data(), zipBytes.size(), 0)) {
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Invalid SW-MP ZIP archive";
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        bool hasLauncher = false;
        bool hasDll = false;
        const mz_uint numFiles = mz_zip_reader_get_num_files(&zip);
        for (mz_uint i = 0; i < numFiles; ++i) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
            const std::string rel = ToLower(NormalizeZipRelPath(st.m_filename));
            if (rel == "sw_mp_launcher.exe") hasLauncher = true;
            else if (rel == "sw_mp.dll") hasDll = true;
        }
        if (!hasLauncher || !hasDll) {
            mz_zip_reader_end(&zip);
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Archive missing sw_mp_launcher.exe or sw_mp.dll";
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        UpdateProgress("swmp", 85, "Extracting files...");
        const fs::path dstRoot(exeDir);
        for (mz_uint i = 0; i < numFiles; ++i) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
            if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
            const std::string rel = NormalizeZipRelPath(st.m_filename);
            if (rel.empty()) continue;
            if (ToLower(rel) == "sw_mp.ini" && FileExistsPath((dstRoot / rel).string())) {
                continue;
            }
            size_t uncompSz = 0;
            void* p = mz_zip_reader_extract_to_heap(&zip, i, &uncompSz, 0);
            if (!p) {
                mz_zip_reader_end(&zip);
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Failed to extract " + rel;
                g_snap.statusText.clear();
                g_workerBusy.store(false);
                NotifyChanged();
                return;
            }
            const bool wrote = WriteExtractedFileSafe(dstRoot / rel, p, uncompSz);
            mz_free(p);
            if (!wrote) {
                mz_zip_reader_end(&zip);
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Failed to write " + rel;
                g_snap.statusText.clear();
                g_workerBusy.store(false);
                NotifyChanged();
                return;
            }
        }
        mz_zip_reader_end(&zip);

        if (FileExistsPath(gameExe)) {
            InstallModDataToGameDir(exeDir, gameExe);
        }

        UpdateProgress("swmp", 100, "Restarting launcher...");
        {
            std::lock_guard<std::mutex> lock(g_updMutex);
            g_snap.restartPending = true;
        }
        MP_LOG_INFO("[UPDATER] Updated SW-MP to %s; restarting launcher...", tag.c_str());

        const std::string newExe = EnsureSlash(exeDir) + "sw_mp_launcher.exe";
        std::string cmd = "\"" + newExe + "\"";
        if (preserveBrowserFlag) cmd += " --browser";
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessA(newExe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                           CREATE_DEFAULT_ERROR_MODE, nullptr, exeDir.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }

        g_workerBusy.store(false);
        if (onRequestRestart) onRequestRestart();
    });
    return true;
}

bool StartUpdateDx12Async(const std::string& gameExePath, std::function<void()> onCompleted) {
    if (!FileExistsPath(gameExePath)) return false;
    const std::string gameDir = EnsureSlash(ParentDir(NormalizeAbsolutePath(gameExePath)));
    if (gameDir.empty()) return false;

    std::string zipUrl, tag;
    {
        std::lock_guard<std::mutex> lock(g_updMutex);
        zipUrl = g_snap.dx12ZipUrl;
        tag = g_snap.latestDx12;
    }
    if (zipUrl.empty()) return false;
    if (g_workerBusy.exchange(true)) return false;
    JoinFinishedWorker();

    UpdateProgress("dx12", 2, "Downloading StarWolvesDX12 " + tag + "...");

    g_worker = std::thread([zipUrl, tag, gameDir, gameExePath, onCompleted]() {
        std::vector<uint8_t> zipBytes;
        std::string err;
        if (!HttpGetBytes(zipUrl, zipBytes, err, [](int pct) {
                UpdateProgress("dx12", pct, "Downloading StarWolvesDX12...");
            })) {
            MP_LOG_ERROR("[UPDATER] DX12 download failed: %s", err.c_str());
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "DX12 download failed: " + err;
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        UpdateProgress("dx12", 78, "Verifying DX12 package...");
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_mem(&zip, zipBytes.data(), zipBytes.size(), 0)) {
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Invalid DX12 ZIP archive";
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        bool hasD3d9 = false;
        const mz_uint numFiles = mz_zip_reader_get_num_files(&zip);
        for (mz_uint i = 0; i < numFiles; ++i) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
            if (ToLower(NormalizeZipRelPath(st.m_filename)) == "d3d9.dll") {
                hasD3d9 = true;
                break;
            }
        }
        if (!hasD3d9) {
            mz_zip_reader_end(&zip);
            {
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "DX12 archive missing d3d9.dll";
                g_snap.statusText.clear();
            }
            g_workerBusy.store(false);
            NotifyChanged();
            return;
        }

        UpdateProgress("dx12", 86, "Installing into Star Wolves directory...");
        const fs::path dstRoot(gameDir);
        for (mz_uint i = 0; i < numFiles; ++i) {
            mz_zip_archive_file_stat st{};
            if (!mz_zip_reader_file_stat(&zip, i, &st)) continue;
            if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
            const std::string rel = NormalizeZipRelPath(st.m_filename);
            if (rel.empty()) continue;

            // Preserve user's existing sw_dx11.ini
            if (ToLower(rel) == "sw_dx11.ini" && FileExistsPath((dstRoot / rel).string())) {
                continue;
            }

            size_t uncompSz = 0;
            void* p = mz_zip_reader_extract_to_heap(&zip, i, &uncompSz, 0);
            if (!p) {
                mz_zip_reader_end(&zip);
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Failed to extract DX12 " + rel;
                g_snap.statusText.clear();
                g_workerBusy.store(false);
                NotifyChanged();
                return;
            }
            const bool wrote = WriteExtractedFileSafe(dstRoot / rel, p, uncompSz);
            mz_free(p);
            if (!wrote) {
                mz_zip_reader_end(&zip);
                std::lock_guard<std::mutex> lock(g_updMutex);
                g_snap.busyTarget.clear();
                g_snap.progressPct = 0;
                g_snap.errorText = "Failed to write DX12 " + rel + " (is game open?)";
                g_snap.statusText.clear();
                g_workerBusy.store(false);
                NotifyChanged();
                return;
            }
        }
        mz_zip_reader_end(&zip);

        // Stamp version file even for older ZIPs that did not include sw_dx12_version.txt
        if (!tag.empty()) {
            WriteExtractedFileSafe(dstRoot / "sw_dx12_version.txt", tag.data(), tag.size());
        }

        if (FileExistsPath(gameDir + "dxgi.dll")) {
            MP_LOG_INFO("[UPDATER] Notice: dxgi.dll exists in game folder — remove older DXVK dxgi.dll if DX12 fails to init.");
        }

        {
            std::lock_guard<std::mutex> lock(g_updMutex);
            g_snap.busyTarget.clear();
            g_snap.progressPct = 100;
            g_snap.statusText.clear();
            g_snap.errorText.clear();
            g_snap.localDx12 = DetectLocalDx12Version(gameExePath);
            RecomputeAvailLocked();
        }
        MP_LOG_INFO("[UPDATER] StarWolvesDX12 %s installed into %s (existing sw_dx11.ini preserved).",
                    tag.c_str(), gameDir.c_str());
        g_workerBusy.store(false);
        NotifyChanged();
        if (onCompleted) onCompleted();
    });
    return true;
}

UpdateSnapshot GetSnapshot() {
    std::lock_guard<std::mutex> lock(g_updMutex);
    return g_snap;
}

} // namespace Updater
} // namespace swmp
