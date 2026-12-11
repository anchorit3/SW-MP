#include "ClientWindow.h"
#include "GameAssets.h"
#include "GameLocator.h"
#include "LocalWebServer.h"
#include "Localization.h"
#include "Updater.h"
#include "../core/Logger.h"
#include "../core/Version.h"
#include "../game/HangarCatalog.h"
#include "../net/EnetTransport.h"
#include "../net/MatchHandoff.h"
#include "../net/Protocol.h"

#include <Windows.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <WebView2.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace swmp {

namespace {

constexpr int kClientW = 1240;
constexpr int kClientH = 740;

constexpr UINT_PTR kUiTimerId        = 1;
constexpr UINT     kTrayMsgId        = WM_APP + 10;
constexpr UINT     kMsgHttpCmd       = WM_APP + 20;
constexpr UINT     kMsgUpdateChanged = WM_APP + 21;
constexpr UINT     kTrayIconUid      = 1;

constexpr int kCtrlOpenBrowser = 1001;
constexpr int kCtrlCopyUrl     = 1002;
constexpr int kCtrlBrowseGame  = 1003;
constexpr int kCtrlQuitApp     = 1004;
constexpr int kCtrlUrlEdit     = 1005;
constexpr int kCtrlStatusLbl   = 1006;
constexpr int kCtrlGameLbl     = 1007;

enum class LaunchPhase {
    Lobby,
    ArmingLaunch,
    InGameHidden,
};

using CreateWV2EnvFn = HRESULT(STDAPICALLTYPE*)(
    PCWSTR browserExecutableFolder,
    PCWSTR userDataFolder,
    ICoreWebView2EnvironmentOptions* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* environmentCreatedHandler);

ClientLaunchOptions g_opts;
HWND   g_hwnd = nullptr;
HBRUSH g_brMain = nullptr;
HFONT  g_browserFont = nullptr;
HWND   g_hwndStatusLbl = nullptr;
HWND   g_hwndUrlEdit   = nullptr;
HWND   g_hwndGameLbl   = nullptr;
bool   g_trayAdded = false;
bool   g_webReady = false;
bool   g_browserMode = false;
bool   g_modDataInstalled = false;
uint64_t g_lastPushedNetRev = 0;
uint64_t g_lastPushedLogRev = 0;
std::atomic<uint64_t> g_catalogRev{1};
std::atomic<bool>     g_shuttingDown{false};

HMODULE                   g_wv2LoaderMod = nullptr;
CreateWV2EnvFn            g_createWv2Env = nullptr;
ICoreWebView2Environment* g_wvEnv = nullptr;
ICoreWebView2Controller*  g_wvCtrl = nullptr;
ICoreWebView2*            g_wv = nullptr;
EventRegistrationToken    g_webMsgToken{};
EventRegistrationToken    g_webResToken{};

std::mutex     g_assetsMutex;
LocalWebServer g_webServer;

struct PendingHttpCmd {
    std::string json;
    std::string response;
    bool        done = false;
};
std::mutex g_httpCmdMutex;
std::condition_variable g_httpCmdCv;
std::deque<std::shared_ptr<PendingHttpCmd>> g_httpCmdQueue;

std::mutex g_netMutex;
std::unique_ptr<EnetTransport> g_transport;
HANDLE g_netThread = nullptr;
std::atomic<bool> g_netThreadRun{false};

std::string g_playerName = "Player";
std::string g_targetIp = "127.0.0.1";
uint16_t    g_port = 27015;
std::unordered_map<uint32_t, std::string> g_peerNames;

PlayerFleetConfig g_localFleet{};
PlayerFleetConfig g_remoteFleet{};
bool        g_localReady = false;
bool        g_remoteReady = false;
bool        g_hasRemoteFleet = false;
std::string g_remoteName;
std::string g_remoteSwMpVersion;
std::string g_remoteDx12Version;
bool        g_remoteProtocolMismatch = false;
uint32_t    g_budgetCredits = kDefaultBudgetCredits;
ArenaPreset g_customMode = ArenaPreset::CoopCustomHangar;
uint32_t    g_arenaSeq = 0;
uint64_t    g_netRev = 1;
bool        g_fleetUserModified = false;

bool        g_autoActionArmed = false;
ULONGLONG   g_autoActionAtMs = 0;
std::string g_autoRole;

LaunchPhase       g_launchPhase = LaunchPhase::Lobby;
ULONGLONG         g_launchFireAtMs = 0;
bool              g_pendingLaunchIsHost = false;
ArenaPreset       g_pendingLaunchPreset = ArenaPreset::CoopCustomHangar;
uint32_t          g_pendingLaunchSeq = 1;
uint32_t          g_pendingLaunchBudget = kDefaultBudgetCredits;
PlayerFleetConfig g_pendingLaunchP1{};
PlayerFleetConfig g_pendingLaunchP2{};

HANDLE       g_gameProc = nullptr;
std::string  g_activeHandoffPath;
std::string  g_activeResultPath;
std::wstring g_lastMatchSummaryW;

// ---------- String & Path Helpers ----------

void CopyFixedStr(char* dst, size_t dstSize, const std::string& src) {
    if (!dst || dstSize == 0) return;
    std::strncpy(dst, src.c_str(), dstSize - 1);
    dst[dstSize - 1] = '\0';
}

bool FileExists(const std::string& path) {
    const DWORD attrs = GetFileAttributesA(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::string GetExeDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string full(buf);
    const size_t slash = full.find_last_of("\\/");
    return (slash != std::string::npos) ? full.substr(0, slash + 1) : ".\\";
}

std::string GetParentDir(const std::string& path) {
    const size_t slash = path.find_last_of("\\/");
    return (slash != std::string::npos) ? path.substr(0, slash) : ".";
}

ArenaPreset ClampCustomMode(ArenaPreset p) {
    return (p == ArenaPreset::DuelCustomHangar)
        ? ArenaPreset::DuelCustomHangar
        : ArenaPreset::CoopCustomHangar;
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string ClampFieldStr(std::string s, size_t maxLen) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    s = s.substr(b, e - b);
    if (s.size() > maxLen) s.resize(maxLen);
    return s;
}

std::string GetProfileIniPath() {
    return GetExeDir() + "sw_mp.ini";
}

bool ParseCsvU8(const std::string& csv, size_t expectedCount, uint8_t* outVals) {
    if (csv.empty() || !outVals) return false;
    std::vector<uint8_t> parsed;
    parsed.reserve(expectedCount);
    std::stringstream ss(csv);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        char* endPtr = nullptr;
        const unsigned long v = std::strtoul(tok.c_str(), &endPtr, 10);
        if (endPtr == tok.c_str() || v > 255ul) return false;
        parsed.push_back(static_cast<uint8_t>(v));
    }
    if (parsed.size() != expectedCount) return false;
    for (size_t i = 0; i < expectedCount; ++i) outVals[i] = parsed[i];
    return true;
}

std::string SerializeBaseLoadout(const BaseLoadout& b) {
    char buf[160] = {};
    std::snprintf(buf, sizeof(buf), "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
                  b.pilotIdx, b.hullVariant, b.pilotVariant,
                  b.turrets[0], b.turrets[1], b.turrets[2], b.turrets[3],
                  b.systems[0], b.systems[1], b.systems[2], b.systems[3], b.systems[4]);
    return std::string(buf);
}

bool ParseBaseLoadout(const std::string& csv, BaseLoadout& out) {
    uint8_t v[12] = {};
    if (!ParseCsvU8(csv, 12u, v)) return false;
    out.pilotIdx = v[0];
    out.hullVariant = v[1];
    out.pilotVariant = v[2];
    for (size_t i = 0; i < 4u; ++i) out.turrets[i] = v[3u + i];
    for (size_t i = 0; i < 5u; ++i) out.systems[i] = v[7u + i];
    return true;
}

std::string SerializePilotSlot(const PilotSlotLoadout& p) {
    char buf[256] = {};
    std::snprintf(buf, sizeof(buf),
                  "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
                  p.active, p.pilotIdx, p.hullIdx, p.skinIdx, p.pilotVariant,
                  p.bigGuns[0], p.bigGuns[1], p.bigGuns[2], p.bigGuns[3],
                  p.smallGuns[0], p.smallGuns[1], p.smallGuns[2], p.smallGuns[3],
                  p.rockets[0], p.rockets[1], p.rockets[2], p.rockets[3],
                  p.systems[0], p.systems[1], p.systems[2], p.systems[3]);
    return std::string(buf);
}

bool ParsePilotSlot(const std::string& csv, PilotSlotLoadout& out) {
    uint8_t v[21] = {};
    if (!ParseCsvU8(csv, 21u, v)) return false;
    out.active = v[0];
    out.pilotIdx = v[1];
    out.hullIdx = v[2];
    out.skinIdx = v[3];
    out.pilotVariant = v[4];
    for (size_t i = 0; i < 4u; ++i) {
        out.bigGuns[i] = v[5u + i];
        out.smallGuns[i] = v[9u + i];
        out.rockets[i] = v[13u + i];
        out.systems[i] = v[17u + i];
    }
    return true;
}

std::string LoadSavedLanguageFromIni() {
    const std::string ini = GetProfileIniPath();
    if (!FileExists(ini)) return std::string();
    char buf[32] = {};
    GetPrivateProfileStringA("Profile", "Language", "", buf, sizeof(buf), ini.c_str());
    return ClampFieldStr(std::string(buf), 16u);
}

void SaveLocalProfileToIni() {
    if (!g_opts.autoRole.empty()) {
        return; // never overwrite saved user profile during automated --role host/join runs
    }
    std::string name, ip, lang;
    uint16_t port = 27015;
    uint32_t budget = kDefaultBudgetCredits;
    ArenaPreset mode = ArenaPreset::CoopCustomHangar;
    PlayerFleetConfig fleet{};
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        name = g_playerName;
        ip = g_targetIp;
        port = g_port;
        budget = g_budgetCredits;
        mode = g_customMode;
        fleet = g_localFleet;
    }
    lang = Localization::GetCurrentLanguage().code;

    const std::string ini = GetProfileIniPath();
    WritePrivateProfileStringA("Profile", "PlayerName", name.c_str(), ini.c_str());
    WritePrivateProfileStringA("Profile", "TargetIp", ip.c_str(), ini.c_str());
    char numBuf[32] = {};
    std::snprintf(numBuf, sizeof(numBuf), "%u", static_cast<unsigned>(port));
    WritePrivateProfileStringA("Profile", "Port", numBuf, ini.c_str());
    if (!lang.empty()) {
        WritePrivateProfileStringA("Profile", "Language", lang.c_str(), ini.c_str());
    }
    std::snprintf(numBuf, sizeof(numBuf), "%u", (mode == ArenaPreset::DuelCustomHangar) ? 1u : 0u);
    WritePrivateProfileStringA("Profile", "CustomMode", numBuf, ini.c_str());
    std::snprintf(numBuf, sizeof(numBuf), "%u", budget);
    WritePrivateProfileStringA("Profile", "BudgetCredits", numBuf, ini.c_str());
    WritePrivateProfileStringA("Profile", "FleetSaved", "1", ini.c_str());

    WritePrivateProfileStringA("Fleet", "Base", SerializeBaseLoadout(fleet.base).c_str(), ini.c_str());
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        char key[16] = {};
        std::snprintf(key, sizeof(key), "Pilot%zu", i);
        WritePrivateProfileStringA("Fleet", key, SerializePilotSlot(fleet.pilots[i]).c_str(), ini.c_str());
    }
}

bool LoadLocalProfileFromIni(std::string& outName, std::string& outIp, uint16_t& outPort,
                             uint32_t& outBudget, ArenaPreset& outMode,
                             PlayerFleetConfig& outFleet, bool& outHasFleet) {
    outHasFleet = false;
    const std::string ini = GetProfileIniPath();
    if (!FileExists(ini)) return false;

    char buf[512] = {};
    GetPrivateProfileStringA("Profile", "PlayerName", "", buf, sizeof(buf), ini.c_str());
    const std::string savedName = ClampFieldStr(std::string(buf), 24u);
    if (!savedName.empty()) outName = savedName;

    GetPrivateProfileStringA("Profile", "TargetIp", "", buf, sizeof(buf), ini.c_str());
    const std::string savedIp = ClampFieldStr(std::string(buf), 40u);
    if (!savedIp.empty()) outIp = savedIp;

    const UINT savedPort = GetPrivateProfileIntA("Profile", "Port", 0, ini.c_str());
    if (savedPort >= 1024u && savedPort <= 65535u) {
        outPort = static_cast<uint16_t>(savedPort);
    }

    const UINT savedMode = GetPrivateProfileIntA("Profile", "CustomMode", 0, ini.c_str());
    outMode = (savedMode == 1u) ? ArenaPreset::DuelCustomHangar : ArenaPreset::CoopCustomHangar;

    const UINT savedBudget = GetPrivateProfileIntA("Profile", "BudgetCredits", 0, ini.c_str());
    if (savedBudget >= kMinBudgetCredits && savedBudget <= kMaxBudgetCredits) {
        outBudget = savedBudget;
    }

    if (GetPrivateProfileIntA("Profile", "FleetSaved", 0, ini.c_str()) == 1) {
        PlayerFleetConfig parsed{};
        GetPrivateProfileStringA("Fleet", "Base", "", buf, sizeof(buf), ini.c_str());
        bool ok = ParseBaseLoadout(std::string(buf), parsed.base);
        for (size_t i = 0; ok && i < kMaxPilotSlots; ++i) {
            char key[16] = {};
            std::snprintf(key, sizeof(key), "Pilot%zu", i);
            GetPrivateProfileStringA("Fleet", key, "", buf, sizeof(buf), ini.c_str());
            ok = ParsePilotSlot(std::string(buf), parsed.pilots[i]);
        }
        if (ok) {
            SanitizeFleetConfig(parsed);
            outFleet = parsed;
            outHasFleet = true;
        }
    }
    return true;
}

std::wstring ResolvePilotRoleW(const PilotSpec& spec) {
    const std::string key = std::string("role.") + (spec.xmlName ? spec.xmlName : "");
    const std::wstring tr = Localization::Tr(key.c_str(), L"");
    if (!tr.empty() && tr != Utf8ToWide(key)) {
        return tr;
    }
    return Utf8ToWide(spec.role ? spec.role : "");
}

// ---------- Minimal Safe JSON Serializer & Parser ----------

void AppendJsonEscaped(std::string& out, const char* s) {
    out.push_back('"');
    if (s) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
            const unsigned char c = *p;
            switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char ubuf[8] = {};
                    std::snprintf(ubuf, sizeof(ubuf), "\\u%04x", static_cast<unsigned>(c));
                    out += ubuf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
            }
        }
    }
    out.push_back('"');
}

void AppendJsonEscapedW(std::string& out, const std::wstring& ws) {
    const std::string u8 = WideToUtf8(ws);
    AppendJsonEscaped(out, u8.c_str());
}

struct FlatJsonField {
    std::string strVal;
    int64_t     intVal = 0;
    bool        boolVal = false;
    bool        isString = false;
    bool        isInt = false;
    bool        isBool = false;
};

void SkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

void AppendCodepointUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool ParseJsonString(const std::string& s, size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            const char esc = s[i++];
            switch (esc) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            case 'u':
                if (i + 4 <= s.size()) {
                    char hex[5] = { s[i], s[i + 1], s[i + 2], s[i + 3], 0 };
                    const uint32_t cp = static_cast<uint32_t>(std::strtoul(hex, nullptr, 16));
                    AppendCodepointUtf8(out, cp);
                    i += 4;
                }
                break;
            default:
                out.push_back(esc);
                break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

std::unordered_map<std::string, FlatJsonField> ParseFlatJsonObject(const std::string& s) {
    std::unordered_map<std::string, FlatJsonField> result;
    size_t i = 0;
    SkipWs(s, i);
    if (i >= s.size() || s[i] != '{') return result;
    ++i;

    while (i < s.size()) {
        SkipWs(s, i);
        if (i >= s.size() || s[i] == '}') break;
        if (s[i] == ',') { ++i; continue; }

        std::string key;
        if (!ParseJsonString(s, i, key)) break;
        SkipWs(s, i);
        if (i >= s.size() || s[i] != ':') break;
        ++i;
        SkipWs(s, i);
        if (i >= s.size()) break;

        FlatJsonField val{};
        if (s[i] == '"') {
            val.isString = true;
            if (!ParseJsonString(s, i, val.strVal)) break;
        } else if (s.compare(i, 4, "true") == 0) {
            val.isBool = true;
            val.boolVal = true;
            i += 4;
        } else if (s.compare(i, 5, "false") == 0) {
            val.isBool = true;
            val.boolVal = false;
            i += 5;
        } else if (s.compare(i, 4, "null") == 0) {
            i += 4;
        } else {
            const char* start = s.c_str() + i;
            char* end = nullptr;
            val.intVal = std::strtoll(start, &end, 10);
            if (end != start) {
                val.isInt = true;
                i = static_cast<size_t>(end - s.c_str());
            } else {
                ++i;
            }
        }
        result[std::move(key)] = std::move(val);
    }
    return result;
}

// ---------- Game DLL Injection & Process Handoff ----------

bool InjectDll(HANDLE hProc, const std::string& dllPath) {
    const size_t len = dllPath.size() + 1;
    void* remoteBuf = VirtualAllocEx(hProc, nullptr, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteBuf) return false;

    SIZE_T written = 0;
    if (!WriteProcessMemory(hProc, remoteBuf, dllPath.c_str(), len, &written) || written != len) {
        VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
        return false;
    }

    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    auto pLoadLib = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryA"));
    if (!pLoadLib) {
        VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
        return false;
    }

    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, pLoadLib, remoteBuf, 0, nullptr);
    if (!hThread) {
        MP_LOG_ERROR("[LAUNCH] CreateRemoteThread failed (%lu)", GetLastError());
        VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
        return false;
    }

    const DWORD waitRes = WaitForSingleObject(hThread, 15000);
    if (waitRes != WAIT_OBJECT_0) {
        MP_LOG_ERROR("[LAUNCH] InjectDll WaitForSingleObject failed (wait=%lu, err=%lu)",
                     waitRes, GetLastError());
        CloseHandle(hThread);
        // Do not VirtualFreeEx(remoteBuf) if the remote thread might wake up later
        return false;
    }

    DWORD exitCode = 0;
    const BOOL gotExit = GetExitCodeThread(hThread, &exitCode);
    CloseHandle(hThread);
    VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
    if (!gotExit || exitCode == 0 || exitCode == STILL_ACTIVE) {
        MP_LOG_ERROR("[LAUNCH] LoadLibraryA failed inside StarWolves.exe (exit=0x%08lX) for %s",
                     exitCode, dllPath.c_str());
        return false;
    }
    MP_LOG_INFO("[LAUNCH] InjectDll OK (HMODULE=0x%08lX)", exitCode);
    return true;
}

// ---------- ENet Pre-Game Networking ----------

void ResetRemotePeerStateLocked() {
    g_peerNames.clear();
    g_remoteReady = false;
    g_hasRemoteFleet = false;
    g_remoteName.clear();
    g_remoteSwMpVersion.clear();
    g_remoteDx12Version.clear();
    g_remoteProtocolMismatch = false;
}

bool IsSwMpVersionMismatchLocked() {
    return g_remoteProtocolMismatch ||
           (!g_remoteSwMpVersion.empty() && g_remoteSwMpVersion != kSwMpVersion);
}

void SendHelloLocked(uint32_t peerId) {
    if (!g_transport) return;
    const UpdateSnapshot upd = Updater::GetSnapshot();
    MsgHello msg{};
    msg.hdr = { MsgType::Hello, 0, kProtocolVersion };
    CopyFixedStr(msg.playerName, sizeof(msg.playerName), g_playerName);
    CopyFixedStr(msg.swMpVersion, sizeof(msg.swMpVersion), kSwMpVersion);
    CopyFixedStr(msg.dx12Version, sizeof(msg.dx12Version), upd.localDx12);
    g_transport->Send(peerId, EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastHelloLocked() {
    if (!g_transport || !g_transport->IsConnected()) return;
    const UpdateSnapshot upd = Updater::GetSnapshot();
    MsgHello msg{};
    msg.hdr = { MsgType::Hello, 0, kProtocolVersion };
    CopyFixedStr(msg.playerName, sizeof(msg.playerName), g_playerName);
    CopyFixedStr(msg.swMpVersion, sizeof(msg.swMpVersion), kSwMpVersion);
    CopyFixedStr(msg.dx12Version, sizeof(msg.dx12Version), upd.localDx12);
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastFleetConfigLocked() {
    if (!g_transport || !g_transport->IsConnected()) return;
    MsgFleetConfig msg{};
    msg.hdr = { MsgType::FleetConfig, 0, kProtocolVersion };
    msg.fleet = g_localFleet;
    msg.isReady = g_localReady ? 1u : 0u;
    CopyFixedStr(msg.playerName, sizeof(msg.playerName), g_playerName);
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void BroadcastBudgetLocked() {
    if (!g_transport || !g_transport->IsConnected() || !g_transport->IsHost()) return;
    MsgHangarBudget msg{};
    msg.hdr = { MsgType::HangarBudget, 0, kProtocolVersion };
    msg.budgetCredits = g_budgetCredits;
    msg.selectedCustomMode = g_customMode;
    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
}

void HandleNetPacketLocked(uint32_t peerId, const std::vector<uint8_t>& payload) {
    if (payload.size() < sizeof(MsgHeader)) return;
    MsgHeader hdr{};
    std::memcpy(&hdr, payload.data(), sizeof(MsgHeader));
    if (hdr.version != kProtocolVersion) {
        g_remoteProtocolMismatch = true;
        char vbuf[32] = {};
        std::snprintf(vbuf, sizeof(vbuf), "proto v%u", static_cast<unsigned>(hdr.version));
        g_remoteSwMpVersion = vbuf;
        g_localReady = false;
        ++g_netRev;
        MP_LOG_ERROR("[NET] Protocol mismatch (partner=%u, local=%u) — update SW-MP!", hdr.version, kProtocolVersion);
        return;
    }

    switch (hdr.type) {
    case MsgType::Hello:
        if (payload.size() >= sizeof(MsgHello)) {
            MsgHello msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.playerName[sizeof(msg.playerName) - 1] = '\0';
            msg.swMpVersion[sizeof(msg.swMpVersion) - 1] = '\0';
            msg.dx12Version[sizeof(msg.dx12Version) - 1] = '\0';
            g_peerNames[peerId] = msg.playerName;
            g_remoteName = msg.playerName;
            g_remoteSwMpVersion = msg.swMpVersion[0] ? msg.swMpVersion : "legacy";
            g_remoteDx12Version = msg.dx12Version[0] ? msg.dx12Version : "none";
            g_remoteProtocolMismatch = (g_remoteSwMpVersion != kSwMpVersion);
            if (g_remoteProtocolMismatch) {
                g_localReady = false;
                MP_LOG_ERROR("[VERSION] SW-MP mismatch! You=%s, Partner=%s. Update SW-MP before playing.",
                             kSwMpVersion, g_remoteSwMpVersion.c_str());
            } else {
                MP_LOG_INFO("[LOBBY] %s connected (SW-MP %s, DX12 %s).",
                            msg.playerName, g_remoteSwMpVersion.c_str(), g_remoteDx12Version.c_str());
            }
            ++g_netRev;
        } else if (payload.size() >= sizeof(MsgHeader) + 32) {
            char oldName[32] = {};
            std::memcpy(oldName, payload.data() + sizeof(MsgHeader), 32);
            oldName[31] = '\0';
            g_peerNames[peerId] = oldName;
            g_remoteName = oldName;
            g_remoteSwMpVersion = "legacy";
            g_remoteDx12Version = "unknown";
            g_remoteProtocolMismatch = true;
            g_localReady = false;
            ++g_netRev;
            MP_LOG_ERROR("[VERSION] Partner %s uses an older SW-MP build.", oldName);
        }
        break;

    case MsgType::Chat:
        if (payload.size() >= sizeof(MsgChat)) {
            MsgChat msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.sender[sizeof(msg.sender) - 1] = '\0';
            msg.text[sizeof(msg.text) - 1] = '\0';
            MP_LOG_INFO("[CHAT] %s: %s", msg.sender, msg.text);
        }
        break;

    case MsgType::FleetConfig:
        if (payload.size() >= sizeof(MsgFleetConfig)) {
            MsgFleetConfig msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            msg.playerName[sizeof(msg.playerName) - 1] = '\0';
            SanitizeFleetConfig(msg.fleet);
            const bool newReady = (msg.isReady != 0u);
            const bool notify = (g_remoteReady != newReady) || !g_hasRemoteFleet;
            g_remoteFleet = msg.fleet;
            g_remoteReady = newReady;
            g_hasRemoteFleet = true;
            if (msg.playerName[0]) g_remoteName = msg.playerName;
            ++g_netRev;
            if (notify) {
                MP_LOG_INFO("[HANGAR] %s -> %s (%u/6, %u)",
                            g_remoteName.empty() ? "Partner" : g_remoteName.c_str(),
                            g_remoteReady ? "READY" : "NOT READY",
                            static_cast<unsigned>(CountActivePilots(g_remoteFleet)),
                            ComputeFleetCost(g_remoteFleet));
            }
        }
        break;

    case MsgType::HangarBudget:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgHangarBudget)) {
            MsgHangarBudget msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            const uint32_t oldB = g_budgetCredits;
            g_budgetCredits = std::clamp(msg.budgetCredits, kMinBudgetCredits, kMaxBudgetCredits);
            g_customMode = ClampCustomMode(msg.selectedCustomMode);
            if (ComputeFleetCost(g_localFleet) > g_budgetCredits && g_localReady) {
                g_localReady = false;
                BroadcastFleetConfigLocked();
            }
            ++g_netRev;
            if (oldB != g_budgetCredits) {
                MP_LOG_INFO("[SHOP] Budget -> %u", g_budgetCredits);
            }
        }
        break;

    case MsgType::LaunchCustom:
        if (g_transport && !g_transport->IsHost() && payload.size() >= sizeof(MsgLaunchCustom)) {
            MsgLaunchCustom msg{};
            std::memcpy(&msg, payload.data(), sizeof(msg));
            SanitizeFleetConfig(msg.p1Fleet);
            SanitizeFleetConfig(msg.p2Fleet);
            g_pendingLaunchIsHost = false;
            g_pendingLaunchPreset = ClampCustomMode(msg.preset);
            g_pendingLaunchSeq    = (msg.arenaSeq > 0u) ? msg.arenaSeq : 1u;
            g_pendingLaunchBudget = g_budgetCredits;
            g_pendingLaunchP1     = msg.p1Fleet;
            g_pendingLaunchP2     = msg.p2Fleet;
            g_launchPhase         = LaunchPhase::ArmingLaunch;
            g_launchFireAtMs      = GetTickCount64() + 900u;
            ++g_netRev;
            MP_LOG_INFO("[LAUNCH] Mission approved! Starting Star Wolves...");
            g_transport->Disconnect();
            g_peerNames.clear();
        }
        break;

    default:
        break;
    }
}

DWORD WINAPI PreGameNetThreadProc(LPVOID) {
    while (g_netThreadRun.load(std::memory_order_acquire)) {
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            const ULONGLONG now = GetTickCount64();

            if (g_launchPhase == LaunchPhase::Lobby && g_autoActionArmed && now >= g_autoActionAtMs) {
                g_autoActionArmed = false;
                if (g_autoRole == "host") {
                    g_peerNames.clear();
                    g_remoteReady = false;
                    g_hasRemoteFleet = false;
                    if (g_transport->StartHost(g_port, 4)) {
                        MP_LOG_INFO("[LOBBY] Hosting on UDP %u as '%s'", g_port, g_playerName.c_str());
                    }
                    ++g_netRev;
                } else if (g_autoRole == "join") {
                    g_peerNames.clear();
                    g_remoteReady = false;
                    g_hasRemoteFleet = false;
                    if (g_transport->Connect(g_targetIp, g_port)) {
                        MP_LOG_INFO("[LOBBY] Connecting to %s:%u as '%s'...",
                                    g_targetIp.c_str(), g_port, g_playerName.c_str());
                    }
                    ++g_netRev;
                }
            }

            if (g_transport && g_launchPhase != LaunchPhase::InGameHidden) {
                std::vector<NetEvent> events;
                g_transport->Poll(events);
                for (const auto& ev : events) {
                    if (ev.type == NetEvent::Type::Connected) {
                        g_peerNames[ev.peerId] = "Partner";
                        g_remoteName = "Partner";
                        MP_LOG_INFO("[LOBBY] Peer #%u connected.", ev.peerId);
                        SendHelloLocked(ev.peerId);
                        BroadcastFleetConfigLocked();
                        if (g_transport->IsHost()) {
                            BroadcastBudgetLocked();
                        }
                        ++g_netRev;
                    } else if (ev.type == NetEvent::Type::Disconnected) {
                        ResetRemotePeerStateLocked();
                        ++g_netRev;
                        if (g_launchPhase == LaunchPhase::Lobby) {
                            MP_LOG_INFO("[LOBBY] Partner disconnected.");
                        }
                    } else if (ev.type == NetEvent::Type::Packet) {
                        HandleNetPacketLocked(ev.peerId, ev.payload);
                    }
                }
            }
        }
        Sleep(12);
    }
    return 0;
}

// ---------- System Tray & Game Launch Helpers ----------

void AddTrayIcon(HWND hwnd) {
    if (g_trayAdded) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayIconUid;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayMsgId;
    nid.hIcon = LoadIconA(nullptr, IDI_APPLICATION);
    const std::wstring tip = Localization::Tr("tray.tip", L"StarWolvesMP Client - Match in Progress");
    std::wcsncpy(nid.szTip, tip.c_str(), 127);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        g_trayAdded = true;
    }
}

void RemoveTrayIcon(HWND hwnd) {
    if (!g_trayAdded) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayIconUid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_trayAdded = false;
}

std::wstring FormatCreditsW(uint32_t val) {
    wchar_t raw[32] = {};
    std::swprintf(raw, 32, L"%u", val);
    std::wstring s(raw);
    std::wstring out;
    int count = 0;
    for (int i = static_cast<int>(s.size()) - 1; i >= 0; --i) {
        if (count > 0 && (count % 3) == 0) out.push_back(L' ');
        out.push_back(s[i]);
        ++count;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

void PushStateIfChanged();

void UpdateBrowserControlLabels();

void ExecuteGameLaunch(HWND hwnd) {
    bool isHost = false;
    ArenaPreset preset = ArenaPreset::CoopCustomHangar;
    uint32_t seq = 1;
    uint32_t budget = kDefaultBudgetCredits;
    PlayerFleetConfig p1{}, p2{};
    std::string playerName, targetIp, gameExe, dllPath;
    uint16_t port = 27015;

    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        if (g_transport) g_transport->Disconnect();
        g_peerNames.clear();
        isHost = g_pendingLaunchIsHost;
        preset = g_pendingLaunchPreset;
        seq    = g_pendingLaunchSeq;
        budget = g_pendingLaunchBudget;
        p1     = g_pendingLaunchP1;
        p2     = g_pendingLaunchP2;
        playerName = g_playerName;
        targetIp   = g_targetIp;
        port       = g_port;
        gameExe    = g_opts.gameExe;
        dllPath    = g_opts.dllPath;
        g_launchPhase = LaunchPhase::InGameHidden;
        ++g_netRev;
    }

    char tempDir[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, tempDir);
    const DWORD pid = GetCurrentProcessId();
    char handoffPath[MAX_PATH] = {};
    char resultPath[MAX_PATH]  = {};
    std::snprintf(handoffPath, sizeof(handoffPath), "%ssw_mp_handoff_%lu_%lu_%u.bin", tempDir, pid, static_cast<unsigned long>(GetTickCount()), seq);
    std::snprintf(resultPath, sizeof(resultPath),   "%ssw_mp_result_%lu_%lu_%u.bin",  tempDir, pid, static_cast<unsigned long>(GetTickCount()), seq);
    DeleteFileA(resultPath);

    MatchHandoffFile hf{};
    hf.magic = kMatchHandoffMagic;
    hf.version = kMatchHandoffVersion;
    hf.isHost = isHost ? 1u : 0u;
    hf.port = port;
    hf.preset = preset;
    hf.arenaSeq = seq;
    hf.budgetCredits = budget;
    CopyFixedStr(hf.playerName, sizeof(hf.playerName), playerName);
    CopyFixedStr(hf.targetIp,   sizeof(hf.targetIp),   targetIp);
    CopyFixedStr(hf.resultPath, sizeof(hf.resultPath), resultPath);
    hf.p1Fleet = p1;
    hf.p2Fleet = p2;

    if (!WriteMatchHandoff(handoffPath, hf)) {
        MP_LOG_ERROR("[LAUNCH] Failed to write handoff file!");
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_launchPhase = LaunchPhase::Lobby;
        ++g_netRev;
        return;
    }

    char portStr[16] = {};
    std::snprintf(portStr, sizeof(portStr), "%u", port);
    SetEnvironmentVariableA("SW_MP_HEADLESS", "1");
    SetEnvironmentVariableA("SW_MP_MATCH_FILE", handoffPath);
    SetEnvironmentVariableA("SW_MP_NAME", playerName.c_str());
    SetEnvironmentVariableA("SW_MP_IP", targetIp.c_str());
    SetEnvironmentVariableA("SW_MP_PORT", portStr);
    SetEnvironmentVariableA("SW_MP_AUTO", nullptr);

    const bool underWine = IsRunningUnderWine();
    const DWORD createFlags = underWine ? 0u : CREATE_SUSPENDED;
    const std::string workDir = GetParentDir(gameExe);
    std::string cmdLine = "\"" + gameExe + "\"";
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (!CreateProcessA(
            gameExe.c_str(),
            cmdLine.data(),
            nullptr, nullptr, FALSE,
            createFlags,
            nullptr,
            workDir.c_str(),
            &si, &pi)) {
        MP_LOG_ERROR("[LAUNCH] CreateProcessA failed (%lu)", GetLastError());
        DeleteFileA(handoffPath);
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_launchPhase = LaunchPhase::Lobby;
        ++g_netRev;
        return;
    }

    if (underWine) {
        // Under Wine/Proton, let the process finish Wine loader initialization before CreateRemoteThread(LoadLibraryA)
        WaitForInputIdle(pi.hProcess, 1500);
        Sleep(150);
        if (WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT) {
            MP_LOG_ERROR("[LAUNCH] StarWolves.exe exited prematurely under Wine before injection");
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            DeleteFileA(handoffPath);
            std::lock_guard<std::mutex> lock(g_netMutex);
            g_launchPhase = LaunchPhase::Lobby;
            ++g_netRev;
            return;
        }
    }

    if (!InjectDll(pi.hProcess, dllPath)) {
        MP_LOG_ERROR("[LAUNCH] Failed to inject %s", dllPath.c_str());
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DeleteFileA(handoffPath);
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_launchPhase = LaunchPhase::Lobby;
        ++g_netRev;
        return;
    }

    if (!underWine) {
        ResumeThread(pi.hThread);
    }
    CloseHandle(pi.hThread);

    g_gameProc = pi.hProcess;
    g_activeHandoffPath = handoffPath;
    g_activeResultPath  = resultPath;
    MP_LOG_INFO("[LAUNCH] StarWolves.exe PID=%lu launched (MP DLL injected).", pi.dwProcessId);

    PushStateIfChanged();
    UpdateBrowserControlLabels();
    if (!g_browserMode) {
        AddTrayIcon(hwnd);
        ShowWindow(hwnd, SW_HIDE);
    }
}

void HandlePostGameRestore(HWND hwnd) {
    if (!g_gameProc) return;
    CloseHandle(g_gameProc);
    g_gameProc = nullptr;
    RemoveTrayIcon(hwnd);

    MatchResultFile res{};
    const bool hasResult = !g_activeResultPath.empty() && ReadMatchResult(g_activeResultPath.c_str(), res);
    if (!g_activeHandoffPath.empty()) DeleteFileA(g_activeHandoffPath.c_str());
    if (!g_activeResultPath.empty())  DeleteFileA(g_activeResultPath.c_str());
    g_activeHandoffPath.clear();
    g_activeResultPath.clear();

    bool wasHost = false;
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        wasHost = g_pendingLaunchIsHost;
        g_launchPhase = LaunchPhase::Lobby;
        g_localReady = false;
        ResetRemotePeerStateLocked();

        if (hasResult) {
            if (res.creditsEarned > 0) {
                g_budgetCredits = std::min(kMaxBudgetCredits, g_budgetCredits + static_cast<uint32_t>(res.creditsEarned));
            }
            const std::wstring outW = (res.outcome == 1u)
                ? Localization::Tr("post.victory", L"VICTORY")
                : (res.outcome == 2u ? Localization::Tr("post.defeat", L"DEFEAT")
                                     : Localization::Tr("post.ended", L"MATCH ENDED"));
            wchar_t wBuf[16] = {};
            std::swprintf(wBuf, 16, L"%u", static_cast<unsigned>(res.wavesCleared));
            g_lastMatchSummaryW = Localization::TrFmt("post.summary", {
                outW,
                std::wstring(wBuf),
                FormatCreditsW(static_cast<uint32_t>(std::max(0, res.creditsEarned)))
            });
            MP_LOG_INFO("[POST-GAME] Earned +%d Cr -> Budget %u", res.creditsEarned, g_budgetCredits);
        } else {
            g_lastMatchSummaryW = Localization::Tr("post.closed", L"Match closed - ready to upgrade fleet");
            MP_LOG_INFO("[POST-GAME] Restoring Client...");
        }

        g_autoRole = wasHost ? "host" : "join";
        g_autoActionArmed = true;
        g_autoActionAtMs = GetTickCount64() + 800u;
        ++g_netRev;
    }

    UpdateBrowserControlLabels();
    ShowWindow(hwnd, SW_SHOW);
    ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
    PushStateIfChanged();
}

// ---------- WebView2 JSON Serialization ----------

std::string BuildFleetJson(const PlayerFleetConfig& cfg) {
    std::string out;
    out.reserve(1280);
    char buf[224] = {};
    std::snprintf(buf, sizeof(buf),
                  "{\"base\":{\"pilotIdx\":%u,\"hullVariant\":%u,\"pilotVariant\":%u,\"cost\":%u,"
                  "\"turrets\":[%u,%u,%u,%u],\"systems\":[%u,%u,%u,%u,%u]},\"pilots\":[",
                  cfg.base.pilotIdx, cfg.base.hullVariant, cfg.base.pilotVariant, ComputeBaseCost(cfg.base),
                  cfg.base.turrets[0], cfg.base.turrets[1], cfg.base.turrets[2], cfg.base.turrets[3],
                  cfg.base.systems[0], cfg.base.systems[1], cfg.base.systems[2], cfg.base.systems[3], cfg.base.systems[4]);
    out += buf;
    for (size_t i = 0; i < kMaxPilotSlots; ++i) {
        const PilotSlotLoadout& p = cfg.pilots[i];
        if (i > 0) out.push_back(',');
        std::snprintf(buf, sizeof(buf),
                      "{\"active\":%s,\"pilotIdx\":%u,\"hullIdx\":%u,\"skinIdx\":%u,\"pilotVariant\":%u,\"cost\":%u,"
                      "\"bigGuns\":[%u,%u,%u,%u],\"smallGuns\":[%u,%u,%u,%u],"
                      "\"rockets\":[%u,%u,%u,%u],\"systems\":[%u,%u,%u,%u]}",
                      p.active ? "true" : "false",
                      p.pilotIdx, p.hullIdx, p.skinIdx, p.pilotVariant, ComputePilotSlotCost(p),
                      p.bigGuns[0], p.bigGuns[1], p.bigGuns[2], p.bigGuns[3],
                      p.smallGuns[0], p.smallGuns[1], p.smallGuns[2], p.smallGuns[3],
                      p.rockets[0], p.rockets[1], p.rockets[2], p.rockets[3],
                      p.systems[0], p.systems[1], p.systems[2], p.systems[3]);
        out += buf;
    }
    out += "]}";
    return out;
}

std::string BuildCatalogJson() {
    std::lock_guard<std::mutex> assetLock(g_assetsMutex);
    const LanguageInfo& curLang = Localization::GetCurrentLanguage();
    const bool useGameLoc = curLang.useGameLoc;

    std::string out;
    out.reserve(24576);
    out += "{\"type\":\"catalog\",\"activeLang\":";
    AppendJsonEscaped(out, curLang.code.c_str());

    out += ",\"langs\":[";
    const auto& langs = Localization::GetLanguages();
    for (size_t i = 0; i < langs.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += "{\"code\":";
        AppendJsonEscaped(out, langs[i].code.c_str());
        out += ",\"name\":";
        AppendJsonEscapedW(out, langs[i].displayName);
        out.push_back('}');
    }
    out += "]";

    out += ",\"strings\":{";
    bool firstStr = true;
    for (const auto& [k, v] : Localization::GetAllStrings()) {
        if (!firstStr) out.push_back(',');
        firstStr = false;
        AppendJsonEscaped(out, k.c_str());
        out.push_back(':');
        AppendJsonEscapedW(out, v);
    }
    out += "}";

    auto emitSlots = [&](const char* hullXmlName) {
        const auto slots = GameAssets::GetHullBlueprintSlots(hullXmlName);
        out += ",\"slots\":[";
        for (size_t sIdx = 0; sIdx < slots.size(); ++sIdx) {
            if (sIdx > 0) out.push_back(',');
            const auto& sl = slots[sIdx];
            char sb[128] = {};
            std::snprintf(sb, sizeof(sb),
                          "{\"catIdx\":%d,\"x\":%d,\"y\":%d,\"alignRight\":%s,\"type\":",
                          sl.catIndex, sl.x, sl.y, sl.alignRight ? "true" : "false");
            out += sb;
            AppendJsonEscaped(out, sl.type.c_str());
            out.push_back('}');
        }
        out.push_back(']');
    };

    out += ",\"baseHull\":{\"xmlName\":\"Mothership\",\"name\":";
    AppendJsonEscapedW(out, GameAssets::ResolveBaseHullName(useGameLoc));
    out += ",\"hp\":2000,\"shield\":200,\"turrets\":4,\"systems\":5";
    emitSlots("Mothership");
    out.push_back('}');

    {
        size_t bvCnt = 0;
        const BaseVariantSpec* bv = GetBaseVariantCatalog(bvCnt);
        out += ",\"baseVariants\":[";
        for (size_t i = 0; i < bvCnt; ++i) {
            if (i > 0) out.push_back(',');
            char b[64] = {};
            std::snprintf(b, sizeof(b), "{\"idx\":%zu,\"xmlName\":", i);
            out += b;
            AppendJsonEscaped(out, bv[i].xmlName);
            out += ",\"name\":";
            const std::wstring fallbackW = Utf8ToWide(bv[i].displayName);
            AppendJsonEscapedW(out, Localization::Tr(bv[i].locKey, fallbackW.c_str()));
            out.push_back('}');
        }
        out.push_back(']');
    }

    {
        struct FactionDef { const char* key; const char* locKey; const wchar_t* defW; };
        static constexpr FactionDef kFactions[] = {
            { "pl",  "skin.pl",  L"Player" },
            { "tri", "skin.tri", L"Triada" },
            { "pir", "skin.pir", L"Pirates" },
            { "pat", "skin.pat", L"Patrol" },
            { "nav", "skin.nav", L"Navy" },
            { "ino", "skin.ino", L"INOCO" },
            { "uss", "skin.uss", L"USS" },
            { "lan", "skin.lan", L"Llanowar" },
        };
        out += ",\"squadSkins\":[";
        for (size_t i = 0; i < sizeof(kFactions) / sizeof(kFactions[0]); ++i) {
            if (i > 0) out.push_back(',');
            out += "{\"key\":";
            AppendJsonEscaped(out, kFactions[i].key);
            out += ",\"name\":";
            AppendJsonEscapedW(out, Localization::Tr(kFactions[i].locKey, kFactions[i].defW));
            out.push_back('}');
        }
        out.push_back(']');
    }

    auto emitHulls = [&]() {
        size_t cnt = 0;
        const HullSpec* arr = GetHullCatalog(cnt);
        out += ",\"hulls\":[";
        for (size_t i = 0; i < cnt; ++i) {
            if (i > 0) out.push_back(',');
            char b[256] = {};
            std::snprintf(b, sizeof(b),
                          "{\"idx\":%zu,\"cost\":%u,\"hp\":%u,\"shield\":%u,"
                          "\"bigGuns\":%u,\"smallGuns\":%u,\"rockets\":%u,\"systems\":%u,\"xmlName\":",
                          i, arr[i].cost, arr[i].hp, arr[i].shield,
                          arr[i].bigGuns, arr[i].smallGuns, arr[i].rockets, arr[i].systems);
            out += b;
            AppendJsonEscaped(out, arr[i].xmlName);
            out += ",\"name\":";
            AppendJsonEscapedW(out, GameAssets::ResolveHullName(arr[i], useGameLoc));

            size_t skinCnt = 0;
            const HullSkinSpec* skins = GetHullSkins(static_cast<uint8_t>(i), skinCnt);
            out += ",\"skins\":[";
            for (size_t sk = 0; sk < skinCnt; ++sk) {
                if (sk > 0) out.push_back(',');
                char sb[48] = {};
                std::snprintf(sb, sizeof(sb), "{\"idx\":%zu,\"xmlName\":", sk);
                out += sb;
                AppendJsonEscaped(out, skins[sk].xmlName);
                out += ",\"factionKey\":";
                AppendJsonEscaped(out, skins[sk].factionKey);
                out += ",\"name\":";
                const std::string skLocKey = std::string("skin.") + skins[sk].factionKey;
                const std::wstring skFallback = Utf8ToWide(skins[sk].displayName);
                AppendJsonEscapedW(out, Localization::Tr(skLocKey.c_str(), skFallback.c_str()));
                out.push_back('}');
            }
            out.push_back(']');

            emitSlots(arr[i].xmlName);
            out.push_back('}');
        }
        out.push_back(']');
    };

    auto emitPilots = [&](const char* field, const PilotSpec* arr, size_t cnt) {
        out += ",\"";
        out += field;
        out += "\":[";
        for (size_t i = 0; i < cnt; ++i) {
            if (i > 0) out.push_back(',');
            const bool hasAlt = PilotHasAltVariant(arr[i].xmlName);
            const char* altXml = hasAlt ? ResolvePilotVariantXmlName(arr[i].xmlName, 1u) : "";
            char b[96] = {};
            std::snprintf(b, sizeof(b), "{\"idx\":%zu,\"cost\":%u,\"hasAlt\":%s,\"xmlName\":",
                          i, arr[i].cost, hasAlt ? "true" : "false");
            out += b;
            AppendJsonEscaped(out, arr[i].xmlName);
            out += ",\"altXmlName\":";
            AppendJsonEscaped(out, altXml);
            out += ",\"name\":";
            AppendJsonEscapedW(out, GameAssets::ResolvePilotName(arr[i], useGameLoc));
            out += ",\"role\":";
            AppendJsonEscapedW(out, ResolvePilotRoleW(arr[i]));
            out.push_back('}');
        }
        out.push_back(']');
    };

    auto emitModules = [&](const char* field, const ModuleSpec* arr, size_t cnt) {
        out += ",\"";
        out += field;
        out += "\":[";
        for (size_t i = 0; i < cnt; ++i) {
            if (i > 0) out.push_back(',');
            char b[64] = {};
            std::snprintf(b, sizeof(b), "{\"idx\":%zu,\"cost\":%u,\"xmlName\":", i, arr[i].cost);
            out += b;
            AppendJsonEscaped(out, arr[i].xmlName);
            out += ",\"name\":";
            AppendJsonEscapedW(out, GameAssets::ResolveModuleName(arr[i], useGameLoc));
            out.push_back('}');
        }
        out.push_back(']');
    };

    emitHulls();
    size_t cnt = 0;
    const PilotSpec* bp = GetBasePilotCatalog(cnt);
    emitPilots("basePilots", bp, cnt);
    const PilotSpec* fp = GetFighterPilotCatalog(cnt);
    emitPilots("fighterPilots", fp, cnt);

    const ModuleSpec* tu = GetTurretCatalog(cnt);
    emitModules("turrets", tu, cnt);
    const ModuleSpec* bs = GetBaseSystemCatalog(cnt);
    emitModules("baseSystems", bs, cnt);
    const ModuleSpec* bg = GetBigGunCatalog(cnt);
    emitModules("bigGuns", bg, cnt);
    const ModuleSpec* sg = GetSmallGunCatalog(cnt);
    emitModules("smallGuns", sg, cnt);
    const ModuleSpec* rk = GetRocketCatalog(cnt);
    emitModules("rockets", rk, cnt);
    const ModuleSpec* fs = GetFighterSystemCatalog(cnt);
    emitModules("fighterSystems", fs, cnt);

    out.push_back('}');
    return out;
}

std::string BuildStateJson() {
    bool isActive = false, isHost = false, isConnected = false;
    bool localReady = false, remoteReady = false, hasRemote = false;
    bool modInstalled = false;
    std::string playerName, targetIp, remoteName, remoteSwMp, remoteDx12, gameExe, dllPath;
    bool swMpMismatch = false;
    uint16_t port = 27015;
    ArenaPreset customMode = ArenaPreset::CoopCustomHangar;
    uint32_t budget = kDefaultBudgetCredits;
    uint64_t netRev = 1;
    PlayerFleetConfig localFleet{}, remoteFleet{};
    LaunchPhase phase = LaunchPhase::Lobby;
    std::wstring summaryW;

    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        isActive     = g_transport && g_transport->IsActive();
        isHost       = g_transport && g_transport->IsHost();
        isConnected  = g_transport && g_transport->IsConnected();
        localReady   = g_localReady;
        remoteReady  = g_remoteReady;
        hasRemote    = g_hasRemoteFleet;
        playerName   = g_playerName;
        targetIp     = g_targetIp;
        remoteName   = g_remoteName;
        remoteSwMp   = g_remoteSwMpVersion;
        remoteDx12   = g_remoteDx12Version;
        swMpMismatch = isConnected && IsSwMpVersionMismatchLocked();
        gameExe      = g_opts.gameExe;
        dllPath      = g_opts.dllPath;
        modInstalled = g_modDataInstalled;
        port         = g_port;
        customMode   = g_customMode;
        budget       = g_budgetCredits;
        netRev       = g_netRev;
        localFleet   = g_localFleet;
        remoteFleet  = g_remoteFleet;
        phase        = g_launchPhase;
        summaryW     = g_lastMatchSummaryW;
    }

    const UpdateSnapshot upd = Updater::GetSnapshot();
    const bool dx12Mismatch = isConnected && !remoteDx12.empty() && !upd.localDx12.empty() &&
                              (upd.localDx12 != remoteDx12);

    const int netState = isConnected
        ? (isHost ? 3 : 4)
        : (isActive ? (isHost ? 1 : 2) : 0);

    uint64_t logRev = 0;
    const std::vector<std::string> logs = Logger::GetRecentLines(&logRev);
    const bool exeReady = FileExists(gameExe) && FileExists(dllPath);
    const uint64_t catRev = g_catalogRev.load();
    const uint64_t combinedRev = netRev * 1000003ULL + logRev * 1009ULL + catRev;

    std::string out;
    out.reserve(7168);
    char hdr[640] = {};
    const bool defaultMuteMusic = (g_opts.autoRole == "join");
    std::snprintf(hdr, sizeof(hdr),
                  "{\"type\":\"state\",\"rev\":%llu,\"catalogRev\":%llu,"
                  "\"netState\":%d,\"isActive\":%s,\"isHost\":%s,\"isConnected\":%s,"
                  "\"port\":%u,\"customMode\":%d,\"budgetCredits\":%u,"
                  "\"localReady\":%s,\"remoteReady\":%s,\"hasRemoteFleet\":%s,"
                  "\"localSpent\":%u,\"remoteSpent\":%u,\"localUnits\":%u,\"remoteUnits\":%u,"
                  "\"launchPhase\":%d,\"gameExeReady\":%s,\"browserMode\":%s,\"modDataInstalled\":%s,"
                  "\"swMpMismatch\":%s,\"dx12Mismatch\":%s,"
                  "\"defaultMuteMusic\":%s,",
                  static_cast<unsigned long long>(combinedRev),
                  static_cast<unsigned long long>(catRev),
                  netState,
                  isActive ? "true" : "false",
                  isHost ? "true" : "false",
                  isConnected ? "true" : "false",
                  static_cast<unsigned>(port),
                  (customMode == ArenaPreset::DuelCustomHangar) ? 1 : 0,
                  budget,
                  localReady ? "true" : "false",
                  remoteReady ? "true" : "false",
                  hasRemote ? "true" : "false",
                  ComputeFleetCost(localFleet),
                  hasRemote ? ComputeFleetCost(remoteFleet) : 0u,
                  static_cast<unsigned>(1u + CountActivePilots(localFleet)),
                  hasRemote ? static_cast<unsigned>(1u + CountActivePilots(remoteFleet)) : 0u,
                  static_cast<int>(phase),
                  exeReady ? "true" : "false",
                  g_browserMode ? "true" : "false",
                  modInstalled ? "true" : "false",
                  swMpMismatch ? "true" : "false",
                  dx12Mismatch ? "true" : "false",
                  defaultMuteMusic ? "true" : "false");
    out += hdr;

    out += "\"budgetPresets\":[";
    for (size_t i = 0; i < kBudgetPresetCount; ++i) {
        if (i > 0) out.push_back(',');
        char bp[24] = {};
        std::snprintf(bp, sizeof(bp), "%u", kBudgetPresets[i]);
        out += bp;
    }
    out += "]";
    out += ",\"playerName\":"; AppendJsonEscaped(out, playerName.c_str());
    out += ",\"targetIp\":";   AppendJsonEscaped(out, targetIp.c_str());
    out += ",\"remoteName\":"; AppendJsonEscaped(out, remoteName.c_str());
    out += ",\"localSwMp\":";  AppendJsonEscaped(out, kSwMpVersion);
    out += ",\"remoteSwMp\":"; AppendJsonEscaped(out, remoteSwMp.c_str());
    out += ",\"localDx12\":";  AppendJsonEscaped(out, upd.localDx12.c_str());
    out += ",\"remoteDx12\":"; AppendJsonEscaped(out, remoteDx12.c_str());
    out += ",\"gameExe\":";    AppendJsonEscaped(out, gameExe.c_str());
    out += ",\"lastMatchSummary\":"; AppendJsonEscapedW(out, summaryW);

    char updBuf[256] = {};
    std::snprintf(updBuf, sizeof(updBuf),
                  ",\"update\":{\"checking\":%s,\"checked\":%s,\"swMpUpdateAvail\":%s,\"dx12UpdateAvail\":%s,\"progressPct\":%d,\"restartPending\":%s,",
                  upd.checking ? "true" : "false",
                  upd.checked ? "true" : "false",
                  upd.swMpUpdateAvail ? "true" : "false",
                  upd.dx12UpdateAvail ? "true" : "false",
                  upd.progressPct,
                  upd.restartPending ? "true" : "false");
    out += updBuf;
    out += "\"latestSwMp\":";  AppendJsonEscaped(out, upd.latestSwMp.c_str());
    out += ",\"latestDx12\":"; AppendJsonEscaped(out, upd.latestDx12.c_str());
    out += ",\"busyTarget\":"; AppendJsonEscaped(out, upd.busyTarget.c_str());
    out += ",\"statusText\":"; AppendJsonEscaped(out, upd.statusText.c_str());
    out += ",\"errorText\":";  AppendJsonEscaped(out, upd.errorText.c_str());
    out.push_back('}');
    out += ",\"localFleet\":";  out += BuildFleetJson(localFleet);
    out += ",\"remoteFleet\":"; out += BuildFleetJson(remoteFleet);

    out += ",\"logs\":[";
    const size_t start = (logs.size() > 80) ? (logs.size() - 80) : 0;
    for (size_t i = start; i < logs.size(); ++i) {
        if (i > start) out.push_back(',');
        AppendJsonEscaped(out, logs[i].c_str());
    }
    out += "]}";
    return out;
}

void PostJsonToWeb(const std::string& json) {
    if (!g_wv || !g_webReady) return;
    const std::wstring wjson = Utf8ToWide(json);
    g_wv->PostWebMessageAsJson(wjson.c_str());
}

void PushCatalogAndStateToWeb() {
    if (!g_wv || !g_webReady) return;
    PostJsonToWeb(BuildCatalogJson());
    PostJsonToWeb(BuildStateJson());
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_lastPushedNetRev = g_netRev;
    }
    Logger::GetRecentLines(&g_lastPushedLogRev);
}

void PushStateIfChanged() {
    if (!g_wv || !g_webReady) return;
    uint64_t curNetRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        curNetRev = g_netRev;
    }
    uint64_t curLogRev = 0;
    Logger::GetRecentLines(&curLogRev);
    if (curNetRev != g_lastPushedNetRev || curLogRev != g_lastPushedLogRev) {
        PostJsonToWeb(BuildStateJson());
        g_lastPushedNetRev = curNetRev;
        g_lastPushedLogRev = curLogRev;
    }
}

bool ResolveAssetByRelPath(const std::string& rawRel, std::vector<uint8_t>& outBytes, std::string& outMime) {
    outBytes.clear();
    outMime.clear();
    std::string rel = rawRel;
    const size_t q = rel.find('?');
    if (q != std::string::npos) rel = rel.substr(0, q);
    const std::string relLower = ToLowerAscii(rel);

    auto stripExt = [](const std::string& s) -> std::string {
        if (s.size() > 4) {
            const std::string ext = ToLowerAscii(s.substr(s.size() - 4));
            if (ext == ".png" || ext == ".ogg" || ext == ".wav") {
                return s.substr(0, s.size() - 4);
            }
        }
        return s;
    };

    std::lock_guard<std::mutex> assetLock(g_assetsMutex);
    const std::vector<uint8_t>* png = nullptr;
    const AudioAsset* audio = nullptr;

    if (relLower == "logo.png") {
        png = GameAssets::GetLogoPng();
    } else if (relLower.compare(0, 3, "bg/") == 0) {
        const int idx = std::atoi(stripExt(rel.substr(3)).c_str());
        png = GameAssets::GetBackgroundPng(idx);
    } else if (relLower.compare(0, 5, "hull/") == 0) {
        const std::string name = stripExt(rel.substr(5));
        png = GameAssets::GetHullPng(name.c_str());
    } else if (relLower.compare(0, 6, "pilot/") == 0) {
        const std::string name = stripExt(rel.substr(6));
        png = GameAssets::GetPilotPng(name.c_str());
    } else if (relLower.compare(0, 7, "module/") == 0) {
        const std::string name = stripExt(rel.substr(7));
        png = GameAssets::GetModulePng(name.c_str());
    } else if (relLower.compare(0, 3, "ui/") == 0) {
        const std::string name = stripExt(rel.substr(3));
        png = GameAssets::GetUiSpritePng(name.c_str());
    } else if (relLower.compare(0, 6, "frame/") == 0) {
        const std::string name = stripExt(rel.substr(6));
        png = GameAssets::GetFramePng(name.c_str());
    } else if (relLower.compare(0, 10, "blueprint/") == 0) {
        const std::string name = stripExt(rel.substr(10));
        png = GameAssets::GetBlueprintPng(name.c_str());
    } else if (relLower.compare(0, 6, "audio/") == 0) {
        const std::string name = stripExt(rel.substr(6));
        audio = GameAssets::GetAudioAsset(name.c_str());
    }

    if (audio && !audio->bytes.empty()) {
        outBytes = audio->bytes;
        outMime = audio->mimeType;
        return true;
    }
    if (png && !png->empty()) {
        outBytes = *png;
        outMime = "image/png";
        return true;
    }
    return false;
}

bool ApplyNewGameExePath(HWND hwnd, const std::string& rawPath, bool saveIni) {
    const std::string norm = NormalizeAbsolutePath(rawPath);
    if (!FileExistsPath(norm)) {
        MP_LOG_ERROR("[ASSETS] Selected StarWolves.exe not found: %s", rawPath.c_str());
        return false;
    }

    const ModInstallResult mr = InstallModDataToGameDir(GetExeDir(), norm);
    {
        std::lock_guard<std::mutex> assetLock(g_assetsMutex);
        Updater::Shutdown();
    GameAssets::Shutdown();
        GameAssets::Init(norm);
        GameAssets::LoadGameLocale(Localization::GetCurrentLanguage().gameLocFolder);
    }
    Updater::RefreshLocalDx12(norm);
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_opts.gameExe = norm;
        g_modDataInstalled = mr.sourceFound && (mr.failed == 0);
        BroadcastHelloLocked();
        ++g_netRev;
    }
    if (saveIni) {
        SaveGameExeToIni(GetExeDir(), norm);
    }
    g_catalogRev.fetch_add(1);
    MP_LOG_INFO("[ASSETS] StarWolves.exe set -> %s (Assets=%s)",
                norm.c_str(), GameAssets::IsDataLoaded() ? "OK" : "NONE");
    UpdateBrowserControlLabels();
    PushCatalogAndStateToWeb();
    return true;
}

void CommitLocalFleetEdit(PlayerFleetConfig edited, bool markModified = true) {
    SanitizeFleetConfig(edited);
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_localFleet = edited;
        if (markModified) g_fleetUserModified = true;
        if (g_localReady) {
            g_localReady = false;
            MP_LOG_INFO("[HANGAR] Fleet modified -> Ready reset.");
        }
        BroadcastFleetConfigLocked();
        ++g_netRev;
    }
    SaveLocalProfileToIni();
    PushStateIfChanged();
}

void HandleWebMessage(HWND hwnd, const std::string& json) {
    auto fields = ParseFlatJsonObject(json);
    auto itCmd = fields.find("cmd");
    if (itCmd == fields.end() || !itCmd->second.isString) return;
    const std::string& cmd = itCmd->second.strVal;

    auto getStr = [&](const char* k, const std::string& def = "") -> std::string {
        auto it = fields.find(k);
        return (it != fields.end() && it->second.isString) ? it->second.strVal : def;
    };
    auto getInt = [&](const char* k, int64_t def = 0) -> int64_t {
        auto it = fields.find(k);
        return (it != fields.end() && it->second.isInt) ? it->second.intVal : def;
    };
    auto getBool = [&](const char* k, bool def = false) -> bool {
        auto it = fields.find(k);
        return (it != fields.end() && it->second.isBool) ? it->second.boolVal : def;
    };

    if (cmd == "ready") {
        g_webReady = true;
        PushCatalogAndStateToWeb();
        return;
    }
    if (cmd == "windowDrag") {
        ReleaseCapture();
        SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return;
    }
    if (cmd == "windowMinimize") {
        ShowWindow(hwnd, SW_MINIMIZE);
        return;
    }
    if (cmd == "windowClose") {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (cmd == "setLang") {
        const std::string code = getStr("code");
        bool loaded = false;
        {
            std::lock_guard<std::mutex> assetLock(g_assetsMutex);
            if (!code.empty() && Localization::LoadLanguage(code)) {
                GameAssets::LoadGameLocale(Localization::GetCurrentLanguage().gameLocFolder);
                loaded = true;
            }
        }
        if (loaded) {
            g_catalogRev.fetch_add(1);
            std::string curName;
            {
                std::lock_guard<std::mutex> lock(g_netMutex);
                curName = g_playerName;
                ++g_netRev;
            }
            const std::wstring title = Localization::TrFmt("app.title", { Utf8ToWide(curName) });
            SetWindowTextW(hwnd, title.c_str());
            if (g_trayAdded) {
                RemoveTrayIcon(hwnd);
                AddTrayIcon(hwnd);
            }
            UpdateBrowserControlLabels();
            SaveLocalProfileToIni();
            PushCatalogAndStateToWeb();
        }
        return;
    }
    if (cmd == "setProfile") {
        std::string nm = ClampFieldStr(getStr("name"), 24u);
        std::string ip = ClampFieldStr(getStr("ip"), 40u);
        const int64_t prt = getInt("port", 0);
        bool changed = false;
        std::string curName;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            const bool active = g_transport && g_transport->IsActive();
            if (!active) {
                if (!nm.empty() && nm != g_playerName) {
                    g_playerName = nm;
                    changed = true;
                }
                if (!ip.empty() && ip != g_targetIp) {
                    g_targetIp = ip;
                    changed = true;
                }
                if (prt >= 1024 && prt <= 65535 && static_cast<uint16_t>(prt) != g_port) {
                    g_port = static_cast<uint16_t>(prt);
                    changed = true;
                }
                if (changed) {
                    ++g_netRev;
                }
            }
            curName = g_playerName;
        }
        if (changed) {
            const std::wstring title = Localization::TrFmt("app.title", { Utf8ToWide(curName) });
            SetWindowTextW(hwnd, title.c_str());
            SaveLocalProfileToIni();
            PushStateIfChanged();
        }
        return;
    }
    if (cmd == "browseGame") {
        std::string curExe;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            curExe = g_opts.gameExe;
        }
        const std::string chosen = BrowseForStarWolvesExe(hwnd, curExe);
        if (!chosen.empty()) {
            ApplyNewGameExePath(hwnd, chosen, true);
        }
        return;
    }
    if (cmd == "setGamePath") {
        const std::string p = getStr("path");
        if (!p.empty()) {
            ApplyNewGameExePath(hwnd, p, true);
        }
        return;
    }
    if (cmd == "host") {
        std::string nm = getStr("name");
        const int64_t prt = getInt("port", 27015);
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            nm = ClampFieldStr(nm, 24u);
            if (nm.empty()) nm = "Host";
            g_playerName = nm;
            g_port = static_cast<uint16_t>(std::clamp<int64_t>(prt, 1024, 65535));
            g_autoActionArmed = false;
            ResetRemotePeerStateLocked();
            g_localReady = false;
            if (g_transport && g_transport->StartHost(g_port, 4)) {
                MP_LOG_INFO("[LOBBY] Hosting on UDP %u as '%s'", g_port, g_playerName.c_str());
            }
            ++g_netRev;
        }
        SaveLocalProfileToIni();
        PushStateIfChanged();
        return;
    }
    if (cmd == "join") {
        std::string nm = getStr("name");
        std::string ip = getStr("ip");
        const int64_t prt = getInt("port", 27015);
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            nm = ClampFieldStr(nm, 24u);
            ip = ClampFieldStr(ip, 40u);
            if (nm.empty()) nm = "Client";
            if (ip.empty()) ip = "127.0.0.1";
            g_playerName = nm;
            g_targetIp = ip;
            g_port = static_cast<uint16_t>(std::clamp<int64_t>(prt, 1024, 65535));
            g_autoActionArmed = false;
            ResetRemotePeerStateLocked();
            g_localReady = false;
            if (!g_fleetUserModified) {
                g_localFleet = MakeStarterFleet(g_budgetCredits, true);
            }
            if (g_transport && g_transport->Connect(g_targetIp, g_port)) {
                MP_LOG_INFO("[LOBBY] Connecting to %s:%u as '%s'...",
                            g_targetIp.c_str(), g_port, g_playerName.c_str());
            }
            ++g_netRev;
        }
        SaveLocalProfileToIni();
        PushStateIfChanged();
        return;
    }
    if (cmd == "disconnect") {
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            g_autoActionArmed = false;
            if (g_transport) g_transport->Disconnect();
            ResetRemotePeerStateLocked();
            g_localReady = false;
            ++g_netRev;
            MP_LOG_INFO("[LOBBY] Disconnected.");
        }
        PushStateIfChanged();
        return;
    }
    if (cmd == "setMode" || cmd == "setBudget") {
        bool edited = false;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            const bool canEdit = !g_transport || !g_transport->IsActive() || g_transport->IsHost();
            if (canEdit) {
                if (cmd == "setMode") {
                    const int64_t m = getInt("mode", 0);
                    g_customMode = (m == 1) ? ArenaPreset::DuelCustomHangar : ArenaPreset::CoopCustomHangar;
                } else {
                    const int64_t b = getInt("budget", kDefaultBudgetCredits);
                    g_budgetCredits = static_cast<uint32_t>(
                        std::clamp<int64_t>(b, kMinBudgetCredits, kMaxBudgetCredits));
                }
                if (ComputeFleetCost(g_localFleet) > g_budgetCredits && g_localReady) {
                    g_localReady = false;
                    BroadcastFleetConfigLocked();
                }
                if (ComputeFleetCost(g_remoteFleet) > g_budgetCredits) {
                    g_remoteReady = false;
                }
                BroadcastBudgetLocked();
                ++g_netRev;
                MP_LOG_INFO("[SHOP] Budget -> %u", g_budgetCredits);
                edited = true;
            }
        }
        if (edited) {
            SaveLocalProfileToIni();
            PushStateIfChanged();
        }
        return;
    }
    if (cmd == "applyStarter") {
        uint32_t bud = kDefaultBudgetCredits;
        bool isClientRole = false;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            bud = g_budgetCredits;
            isClientRole = (g_transport && g_transport->IsActive() && !g_transport->IsHost())
                        || (g_opts.autoRole == "join" && !(g_transport && g_transport->IsHost()));
            g_fleetUserModified = false;
        }
        CommitLocalFleetEdit(MakeStarterFleet(bud, isClientRole), false);
        return;
    }
    if (cmd == "clearPilots") {
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        for (size_t i = 0; i < kMaxPilotSlots; ++i) {
            cfg.pilots[i].active = 0u;
            StripPilotModules(cfg.pilots[i]);
        }
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setBasePilot") {
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.base.pilotIdx = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setBaseTurret") {
        const int64_t idx = getInt("slot", -1);
        if (idx < 0 || idx >= static_cast<int64_t>(kMaxBaseTurrets)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.base.turrets[idx] = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setBaseSystem") {
        const int64_t idx = getInt("slot", -1);
        if (idx < 0 || idx >= static_cast<int64_t>(kMaxBaseSystems)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.base.systems[idx] = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setPilotActive") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.pilots[slot - 1].active = getBool("active", true) ? 1u : 0u;
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setPilotIdx") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.pilots[slot - 1].pilotIdx = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setPilotHull") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        PilotSlotLoadout& ps = cfg.pilots[slot - 1];
        size_t oldSkinCnt = 0;
        const HullSkinSpec* oldSkins = GetHullSkins(ps.hullIdx, oldSkinCnt);
        const char* curFaction = (oldSkins && ps.skinIdx < oldSkinCnt) ? oldSkins[ps.skinIdx].factionKey : "pl";
        ps.hullIdx = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        ps.skinIdx = FindHullSkinByFaction(ps.hullIdx, curFaction);
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setBaseVariant") {
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.base.hullVariant = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setBasePilotVariant") {
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.base.pilotVariant = (getInt("val", 0) != 0) ? 1u : 0u;
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setPilotVariant") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.pilots[slot - 1].pilotVariant = (getInt("val", 0) != 0) ? 1u : 0u;
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setPilotSkin") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        cfg.pilots[slot - 1].skinIdx = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setSquadSkin") {
        const std::string faction = getStr("faction");
        if (faction.empty()) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        ApplySquadFactionSkin(cfg, faction.c_str());
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setSquadPilotVariant") {
        const uint8_t varIdx = (getInt("val", 0) != 0) ? 1u : 0u;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        ApplySquadPilotVariant(cfg, varIdx);
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "setFighterModule") {
        const int64_t slot = getInt("slot", 0);
        const int64_t mSlot = getInt("mSlot", -1);
        const std::string cat = getStr("cat");
        const uint8_t val = static_cast<uint8_t>(std::clamp<int64_t>(getInt("val", 0), 0, 255));
        if (slot < 1 || slot > static_cast<int64_t>(kMaxPilotSlots) || mSlot < 0 || mSlot >= static_cast<int64_t>(kMaxFighterSlots)) {
            return;
        }
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        PilotSlotLoadout& ps = cfg.pilots[slot - 1];
        if (cat == "bigGuns") ps.bigGuns[mSlot] = val;
        else if (cat == "smallGuns") ps.smallGuns[mSlot] = val;
        else if (cat == "rockets") ps.rockets[mSlot] = val;
        else if (cat == "fighterSystems") ps.systems[mSlot] = val;
        else return;
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "autoEquip") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 0 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        uint32_t bud = kDefaultBudgetCredits;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
            bud = g_budgetCredits;
        }
        if (slot == 0) {
            AutoEquipBaseLoadout(cfg.base, ComputeAutoEquipBudgetForBase(cfg, bud));
        } else {
            const size_t pIdx = static_cast<size_t>(slot - 1);
            cfg.pilots[pIdx].active = 1u;
            AutoEquipPilotSlot(cfg.pilots[pIdx], ComputeAutoEquipBudgetForPilot(cfg, pIdx, bud));
        }
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "stripShip") {
        const int64_t slot = getInt("slot", 0);
        if (slot < 0 || slot > static_cast<int64_t>(kMaxPilotSlots)) return;
        PlayerFleetConfig cfg{};
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            cfg = g_localFleet;
        }
        if (slot == 0) StripBaseModules(cfg.base);
        else StripPilotModules(cfg.pilots[slot - 1]);
        CommitLocalFleetEdit(cfg);
        return;
    }
    if (cmd == "toggleReady") {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            if (g_transport && g_transport->IsConnected()) {
                const uint32_t spent = ComputeFleetCost(g_localFleet);
                if (IsSwMpVersionMismatchLocked()) {
                    MP_LOG_ERROR("[VERSION] SW-MP version mismatch (%s != %s) — update SW-MP first!",
                                 kSwMpVersion, g_remoteSwMpVersion.c_str());
                } else if (!g_localReady && spent > g_budgetCredits) {
                    MP_LOG_ERROR("[HANGAR] Over budget (%u > %u)", spent, g_budgetCredits);
                } else {
                    g_localReady = !g_localReady;
                    BroadcastFleetConfigLocked();
                    ++g_netRev;
                    MP_LOG_INFO("[HANGAR] Ready -> %s", g_localReady ? "YES" : "NO");
                }
                changed = true;
            }
        }
        if (changed) PushStateIfChanged();
        return;
    }
    if (cmd == "launchMission") {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            if (g_transport && g_transport->IsConnected() && g_transport->IsHost() &&
                !IsSwMpVersionMismatchLocked() &&
                g_localReady && g_remoteReady && g_hasRemoteFleet &&
                ComputeFleetCost(g_localFleet) <= g_budgetCredits &&
                ComputeFleetCost(g_remoteFleet) <= g_budgetCredits) {
                if (!FileExists(g_opts.gameExe) || !FileExists(g_opts.dllPath)) {
                    MP_LOG_ERROR("[LAUNCH] Missing StarWolves.exe or sw_mp.dll!");
                    changed = true;
                } else {
                    ++g_arenaSeq;
                    MsgLaunchCustom msg{};
                    msg.hdr      = { MsgType::LaunchCustom, 0, kProtocolVersion };
                    msg.arenaSeq = g_arenaSeq;
                    msg.preset   = g_customMode;
                    msg.p1Fleet  = g_localFleet;
                    msg.p2Fleet  = g_remoteFleet;
                    CopyFixedStr(msg.sender, sizeof(msg.sender), g_playerName);
                    g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);

                    g_pendingLaunchIsHost = true;
                    g_pendingLaunchPreset = g_customMode;
                    g_pendingLaunchSeq    = g_arenaSeq;
                    g_pendingLaunchBudget = g_budgetCredits;
                    g_pendingLaunchP1     = g_localFleet;
                    g_pendingLaunchP2     = g_remoteFleet;
                    g_launchPhase         = LaunchPhase::ArmingLaunch;
                    g_launchFireAtMs      = GetTickCount64() + 300u;
                    ++g_netRev;
                    MP_LOG_INFO("[LAUNCH] Launching Star Wolves #%u...", g_arenaSeq);
                    changed = true;
                }
            }
        }
        if (changed) PushStateIfChanged();
        return;
    }
    if (cmd == "sendChat") {
        const std::string text = getStr("text");
        if (text.empty()) return;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            MP_LOG_INFO("[CHAT] %s: %s", g_playerName.c_str(), text.c_str());
            if (g_transport && g_transport->IsConnected()) {
                MsgChat msg{};
                msg.hdr = { MsgType::Chat, 0, kProtocolVersion };
                CopyFixedStr(msg.sender, sizeof(msg.sender), g_playerName);
                CopyFixedStr(msg.text, sizeof(msg.text), text);
                g_transport->Broadcast(EnetTransport::kChanReliable, &msg, sizeof(msg), true);
            }
        }
        PushStateIfChanged();
        return;
    }
    if (cmd == "checkUpdates") {
        Updater::CheckForUpdatesAsync();
        return;
    }
    if (cmd == "updateSwMp") {
        if (g_gameProc) {
            MP_LOG_ERROR("[UPDATER] Close Star Wolves before updating SW-MP.");
            PushStateIfChanged();
            return;
        }
        Updater::StartUpdateSwMpAsync(g_opts.forceBrowser, [hwnd]() {
            if (hwnd && !g_shuttingDown.load()) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
        });
        return;
    }
    if (cmd == "updateDx12") {
        if (g_gameProc) {
            MP_LOG_ERROR("[UPDATER] Close Star Wolves before installing/updating DX12.");
            PushStateIfChanged();
            return;
        }
        std::string gameExe;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            gameExe = g_opts.gameExe;
        }
        if (!FileExistsPath(gameExe)) {
            MP_LOG_ERROR("[UPDATER] Locate StarWolves.exe first.");
            PushStateIfChanged();
            return;
        }
        Updater::StartUpdateDx12Async(gameExe, []() {
            std::lock_guard<std::mutex> lock(g_netMutex);
            BroadcastHelloLocked();
            ++g_netRev;
        });
        return;
    }
}

// ---------- Lightweight WebView2 COM Callback Implementations ----------

template <typename TInterface, typename TInvokeFn>
class SimpleComHandler final : public TInterface {
public:
    explicit SimpleComHandler(TInvokeFn fn) : m_ref(1), m_fn(std::move(fn)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown) {
            *ppv = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

protected:
    LONG      m_ref;
    TInvokeFn m_fn;
};

class EnvCreatedHandler final : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    EnvCreatedHandler(HWND hwnd) : m_ref(1), m_hwnd(hwnd) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* env) override;

private:
    LONG m_ref;
    HWND m_hwnd;
};

class CtrlCreatedHandler final : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    CtrlCreatedHandler(HWND hwnd) : m_ref(1), m_hwnd(hwnd) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller* controller) override;

private:
    LONG m_ref;
    HWND m_hwnd;
};

class WebMessageHandler final : public ICoreWebView2WebMessageReceivedEventHandler {
public:
    explicit WebMessageHandler(HWND hwnd) : m_ref(1), m_hwnd(hwnd) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebMessageReceivedEventHandler) {
            *ppv = static_cast<ICoreWebView2WebMessageReceivedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR rawMsg = nullptr;
        if (SUCCEEDED(args->get_WebMessageAsJson(&rawMsg)) && rawMsg) {
            const std::string utf8 = WideToUtf8(rawMsg);
            CoTaskMemFree(rawMsg);
            try {
                HandleWebMessage(m_hwnd, utf8);
            } catch (const std::exception& ex) {
                MP_LOG_ERROR("[UI] HandleWebMessage exception: %s", ex.what());
            } catch (...) {
                MP_LOG_ERROR("[UI] HandleWebMessage unknown exception");
            }
        }
        return S_OK;
    }

private:
    LONG m_ref;
    HWND m_hwnd;
};

class WebResourceHandler final : public ICoreWebView2WebResourceRequestedEventHandler {
public:
    WebResourceHandler() : m_ref(1) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebResourceRequestedEventHandler) {
            *ppv = static_cast<ICoreWebView2WebResourceRequestedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        if (!args || !g_wvEnv) return S_OK;
        ICoreWebView2WebResourceRequest* req = nullptr;
        if (FAILED(args->get_Request(&req)) || !req) return S_OK;

        LPWSTR uriW = nullptr;
        std::string uri;
        if (SUCCEEDED(req->get_Uri(&uriW)) && uriW) {
            uri = WideToUtf8(uriW);
            CoTaskMemFree(uriW);
        }
        req->Release();

        std::vector<uint8_t> bytes;
        std::string mime;
        static constexpr const char* kPrefixes[] = {
            "https://swmp.app/assets/",
            "https://swmp.assets/",
        };
        for (const char* pfx : kPrefixes) {
            const size_t pfxLen = std::strlen(pfx);
            if (uri.compare(0, pfxLen, pfx) == 0) {
                ResolveAssetByRelPath(uri.substr(pfxLen), bytes, mime);
                break;
            }
        }

        ICoreWebView2WebResourceResponse* resp = nullptr;
        if (!bytes.empty() && !mime.empty()) {
            IStream* stream = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
            if (stream) {
                const std::wstring hdrs = L"Content-Type: " + Utf8ToWide(mime) +
                                          L"\r\nCache-Control: max-age=3600\r\nAccess-Control-Allow-Origin: *";
                g_wvEnv->CreateWebResourceResponse(stream, 200, L"OK", hdrs.c_str(), &resp);
                stream->Release();
            }
        }
        if (!resp) {
            g_wvEnv->CreateWebResourceResponse(nullptr, 404, L"Not Found", L"Content-Type: text/plain", &resp);
        }
        if (resp) {
            args->put_Response(resp);
            resp->Release();
        }
        return S_OK;
    }

private:
    LONG m_ref;
};

void CleanupWebView2();
void StartBrowserMode(HWND hwnd);

void UpdateBrowserControlLabels() {
    if (!g_browserMode || !g_hwnd) return;
    if (g_hwndStatusLbl) {
        std::wstring st;
        if (g_gameProc) {
            st = Localization::Tr("browser.status_ingame", L"Star Wolves is running. Keep this window open until the match ends.");
        } else {
            st = Localization::Tr("browser.status_ready", L"Launcher UI is active in your web browser (Wine / Compatibility mode).");
        }
        SetWindowTextW(g_hwndStatusLbl, st.c_str());
    }
    if (g_hwndGameLbl) {
        std::string exeCopy;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            exeCopy = g_opts.gameExe;
        }
        std::wstring txt;
        if (FileExistsPath(exeCopy)) {
            txt = L"StarWolves.exe: " + Utf8ToWide(exeCopy);
        } else {
            txt = Localization::Tr("browser.game_missing", L"StarWolves.exe: NOT FOUND - click 'Browse StarWolves.exe...'");
        }
        SetWindowTextW(g_hwndGameLbl, txt.c_str());
    }
}

void CopyTextToClipboard(HWND hwnd, const std::string& text) {
    if (text.empty()) return;
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    if (hg) {
        void* p = GlobalLock(hg);
        if (p) {
            std::memcpy(p, text.c_str(), text.size() + 1);
            GlobalUnlock(hg);
            SetClipboardData(CF_TEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

bool TryLoadWebView2Loader() {
    if (g_createWv2Env) return true;
    const std::string localDll = GetExeDir() + "WebView2Loader.dll";
    const std::wstring localDllW = Utf8ToWide(localDll);
    HMODULE mod = LoadLibraryW(localDllW.c_str());
    if (!mod) {
        mod = LoadLibraryW(L"WebView2Loader.dll");
    }
    if (!mod) {
        MP_LOG_INFO("[UI] WebView2Loader.dll not available; using browser UI fallback.");
        return false;
    }
    auto fn = reinterpret_cast<CreateWV2EnvFn>(GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!fn) {
        FreeLibrary(mod);
        MP_LOG_INFO("[UI] CreateCoreWebView2EnvironmentWithOptions missing; using browser UI fallback.");
        return false;
    }
    g_wv2LoaderMod = mod;
    g_createWv2Env = fn;
    return true;
}

void StartBrowserMode(HWND hwnd) {
    if (g_browserMode) return;
    g_browserMode = true;
    CleanupWebView2();

    // Ensure window uses standard framed dialog-like chrome (in case WebView2 failed async after WS_POPUP creation)
    const LONG_PTR curStyle = GetWindowLongPtrW(hwnd, GWL_STYLE);
    constexpr LONG_PTR kBrowserStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
    if ((curStyle & WS_POPUP) != 0 || (curStyle & WS_CAPTION) == 0) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, kBrowserStyle);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const int bw = 580;
        const int bh = 250;
        const int bx = work.left + std::max(0, static_cast<int>(work.right - work.left - bw) / 2);
        const int by = work.top + std::max(0, static_cast<int>(work.bottom - work.top - bh) / 2);
        SetWindowPos(hwnd, nullptr, bx, by, bw, bh, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_SHOWWINDOW);
    }

    LocalWebHandlers handlers{};
    handlers.onAsset = [](const std::string& rel) -> HttpResponse {
        std::vector<uint8_t> bytes;
        std::string mime;
        if (!ResolveAssetByRelPath(rel, bytes, mime) || bytes.empty()) {
            return { 404, "Not Found", "text/plain", {}, "" };
        }
        HttpResponse r;
        r.status = 200;
        r.statusText = "OK";
        r.contentType = std::move(mime);
        r.extraHeaders = "Cache-Control: max-age=3600\r\n";
        r.body = std::move(bytes);
        return r;
    };
    handlers.onCatalog = []() -> std::string {
        return BuildCatalogJson();
    };
    handlers.onState = [](uint64_t clientRev, uint64_t clientCatRev, bool& outChanged) -> std::string {
        uint64_t netRev = 0;
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            netRev = g_netRev;
        }
        uint64_t logRev = 0;
        Logger::GetRecentLines(&logRev);
        const uint64_t catRev = g_catalogRev.load();
        const uint64_t combinedRev = netRev * 1000003ULL + logRev * 1009ULL + catRev;
        if (clientRev != 0 && combinedRev == clientRev && catRev == clientCatRev) {
            outChanged = false;
            return {};
        }
        outChanged = true;
        return BuildStateJson();
    };
    handlers.onCommand = [hwnd](const std::string& jsonBody) -> std::string {
        if (g_shuttingDown.load()) return "{\"ok\":false}";
        auto req = std::make_shared<PendingHttpCmd>();
        req->json = jsonBody;
        {
            std::lock_guard<std::mutex> lock(g_httpCmdMutex);
            g_httpCmdQueue.push_back(req);
        }
        PostMessageW(hwnd, kMsgHttpCmd, 0, 0);
        std::unique_lock<std::mutex> ulock(g_httpCmdMutex);
        g_httpCmdCv.wait_for(ulock, std::chrono::seconds(10), [&]() {
            return req->done || g_shuttingDown.load();
        });
        return req->done ? req->response : BuildStateJson();
    };

    const std::string uiDir = GetExeDir() + "ui";
    if (!g_webServer.Start(uiDir, std::move(handlers))) {
        MP_LOG_ERROR("[WEB] Failed to start local browser UI server!");
    }

    if (!g_browserFont) {
        g_browserFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    const std::wstring urlW = Utf8ToWide(g_webServer.GetUrl());

    g_hwndStatusLbl = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
        20, 16, 525, 36, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlStatusLbl)), hInst, nullptr);

    g_hwndUrlEdit = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", urlW.c_str(), WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
        20, 58, 525, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlUrlEdit)), hInst, nullptr);

    HWND bOpen = CreateWindowExW(
        0, L"BUTTON", Localization::Tr("browser.btn_open", L"Open in Browser").c_str(),
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        20, 94, 160, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlOpenBrowser)), hInst, nullptr);

    HWND bCopy = CreateWindowExW(
        0, L"BUTTON", Localization::Tr("browser.btn_copy", L"Copy URL").c_str(),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        190, 94, 115, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlCopyUrl)), hInst, nullptr);

    HWND bBrowse = CreateWindowExW(
        0, L"BUTTON", Localization::Tr("browser.btn_browse", L"Browse StarWolves.exe...").c_str(),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        315, 94, 165, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlBrowseGame)), hInst, nullptr);

    HWND bQuit = CreateWindowExW(
        0, L"BUTTON", Localization::Tr("browser.btn_quit", L"Quit").c_str(),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        488, 94, 57, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlQuitApp)), hInst, nullptr);

    g_hwndGameLbl = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS | SS_LEFT,
        20, 140, 525, 42, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlGameLbl)), hInst, nullptr);

    if (g_browserFont) {
        for (HWND c : { g_hwndStatusLbl, g_hwndUrlEdit, bOpen, bCopy, bBrowse, bQuit, g_hwndGameLbl }) {
            if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_browserFont), TRUE);
        }
    }

    UpdateBrowserControlLabels();

    if (!g_opts.noOpenBrowser && g_webServer.IsRunning()) {
        const std::string url = g_webServer.GetUrl();
        ShellExecuteA(hwnd, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

HRESULT STDMETHODCALLTYPE EnvCreatedHandler::Invoke(HRESULT result, ICoreWebView2Environment* env) {
    if (FAILED(result) || !env) {
        MP_LOG_ERROR("[UI] WebView2 environment creation failed (0x%08X) - switching to browser mode",
                     static_cast<unsigned>(result));
        StartBrowserMode(m_hwnd);
        return S_OK;
    }
    g_wvEnv = env;
    g_wvEnv->AddRef();

    auto* ctrlHandler = new CtrlCreatedHandler(m_hwnd);
    const HRESULT hr = env->CreateCoreWebView2Controller(m_hwnd, ctrlHandler);
    ctrlHandler->Release();
    if (FAILED(hr)) {
        MP_LOG_ERROR("[UI] CreateCoreWebView2Controller failed (0x%08X) - switching to browser mode",
                     static_cast<unsigned>(hr));
        StartBrowserMode(m_hwnd);
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CtrlCreatedHandler::Invoke(HRESULT result, ICoreWebView2Controller* controller) {
    if (FAILED(result) || !controller) {
        MP_LOG_ERROR("[UI] WebView2 controller creation failed (0x%08X) - switching to browser mode",
                     static_cast<unsigned>(result));
        StartBrowserMode(m_hwnd);
        return S_OK;
    }

    g_wvCtrl = controller;
    g_wvCtrl->AddRef();

    ICoreWebView2Controller2* ctrl2 = nullptr;
    if (SUCCEEDED(controller->QueryInterface(IID_ICoreWebView2Controller2, reinterpret_cast<void**>(&ctrl2))) && ctrl2) {
        COREWEBVIEW2_COLOR bg{ 255, 7, 12, 22 };
        ctrl2->put_DefaultBackgroundColor(bg);
        ctrl2->Release();
    }

    RECT rc{};
    GetClientRect(m_hwnd, &rc);
    g_wvCtrl->put_Bounds(rc);
    g_wvCtrl->put_IsVisible(TRUE);

    if (FAILED(g_wvCtrl->get_CoreWebView2(&g_wv)) || !g_wv) {
        MP_LOG_ERROR("[UI] get_CoreWebView2 failed - switching to browser mode");
        StartBrowserMode(m_hwnd);
        return S_OK;
    }

    ICoreWebView2Settings* settings = nullptr;
    if (SUCCEEDED(g_wv->get_Settings(&settings)) && settings) {
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);
        settings->put_IsScriptEnabled(TRUE);
        settings->put_IsWebMessageEnabled(TRUE);
        settings->Release();
    }

    ICoreWebView2_3* wv3 = nullptr;
    if (SUCCEEDED(g_wv->QueryInterface(IID_ICoreWebView2_3, reinterpret_cast<void**>(&wv3))) && wv3) {
        const std::wstring uiDir = Utf8ToWide(GetExeDir() + "ui");
        wv3->SetVirtualHostNameToFolderMapping(
            L"swmp.app",
            uiDir.c_str(),
            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->Release();
    }

    auto* msgHandler = new WebMessageHandler(m_hwnd);
    g_wv->add_WebMessageReceived(msgHandler, &g_webMsgToken);
    msgHandler->Release();

    g_wv->AddWebResourceRequestedFilter(L"https://swmp.app/assets/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    g_wv->AddWebResourceRequestedFilter(L"https://swmp.assets/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    auto* resHandler = new WebResourceHandler();
    g_wv->add_WebResourceRequested(resHandler, &g_webResToken);
    resHandler->Release();

    g_wv->Navigate(L"https://swmp.app/index.html");
    MP_LOG_INFO("[UI] WebView2 ready.");
    return S_OK;
}

void InitWebView2(HWND hwnd) {
    if (g_opts.forceBrowser || IsRunningUnderWine() || !TryLoadWebView2Loader()) {
        StartBrowserMode(hwnd);
        return;
    }
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", L"--autoplay-policy=no-user-gesture-required");
    char tmpDir[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, tmpDir);
    const std::string tag = g_opts.autoRole.empty() ? "default" : g_opts.autoRole;
    const std::wstring udf = Utf8ToWide(std::string(tmpDir) + "StarWolvesMP_WV2_" + tag);

    auto* envHandler = new EnvCreatedHandler(hwnd);
    const HRESULT hr = g_createWv2Env(nullptr, udf.c_str(), nullptr, envHandler);
    envHandler->Release();
    if (FAILED(hr)) {
        MP_LOG_ERROR("[UI] CreateCoreWebView2EnvironmentWithOptions failed (0x%08X) - switching to browser mode",
                     static_cast<unsigned>(hr));
        StartBrowserMode(hwnd);
    }
}

void CleanupWebView2() {
    g_webReady = false;
    if (g_wv) {
        g_wv->remove_WebMessageReceived(g_webMsgToken);
        g_wv->remove_WebResourceRequested(g_webResToken);
        g_wv->Release();
        g_wv = nullptr;
    }
    if (g_wvCtrl) {
        g_wvCtrl->Close();
        g_wvCtrl->Release();
        g_wvCtrl = nullptr;
    }
    if (g_wvEnv) {
        g_wvEnv->Release();
        g_wvEnv = nullptr;
    }
}

// ---------- Window Procedure ----------

LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
        DWORD cornerPref = 2; // DWMWCP_ROUND on Windows 11
        DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
        g_brMain = CreateSolidBrush(RGB(12, 20, 34));
        SetTimer(hwnd, kUiTimerId, 100, nullptr);
        InitWebView2(hwnd);
        return 0;
    }

    case WM_ERASEBKGND: {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (g_brMain) FillRect(reinterpret_cast<HDC>(wParam), &rc, g_brMain);
        return 1;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, RGB(212, 236, 245));
        SetBkColor(hdc, RGB(12, 20, 34));
        if (g_brMain) return reinterpret_cast<LRESULT>(g_brMain);
        break;
    }

    case WM_SIZE:
        if (g_wvCtrl) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            g_wvCtrl->put_Bounds(rc);
        }
        return 0;

    case kMsgHttpCmd: {
        std::deque<std::shared_ptr<PendingHttpCmd>> batch;
        {
            std::lock_guard<std::mutex> lock(g_httpCmdMutex);
            batch.swap(g_httpCmdQueue);
        }
        for (auto& req : batch) {
            if (!req) continue;
            try {
                HandleWebMessage(hwnd, req->json);
            } catch (const std::exception& ex) {
                MP_LOG_ERROR("[UI] HTTP HandleWebMessage exception: %s", ex.what());
            } catch (...) {
                MP_LOG_ERROR("[UI] HTTP HandleWebMessage unknown exception");
            }
            req->response = BuildStateJson();
            {
                std::lock_guard<std::mutex> lock(g_httpCmdMutex);
                req->done = true;
            }
            g_httpCmdCv.notify_all();
        }
        return 0;
    }

    case kMsgUpdateChanged:
        PushStateIfChanged();
        return 0;

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        if (id == kCtrlOpenBrowser && g_webServer.IsRunning()) {
            const std::string url = g_webServer.GetUrl();
            ShellExecuteA(hwnd, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == kCtrlCopyUrl && g_webServer.IsRunning()) {
            CopyTextToClipboard(hwnd, g_webServer.GetUrl());
            return 0;
        }
        if (id == kCtrlBrowseGame) {
            std::string curExe;
            {
                std::lock_guard<std::mutex> lock(g_netMutex);
                curExe = g_opts.gameExe;
            }
            const std::string chosen = BrowseForStarWolvesExe(hwnd, curExe);
            if (!chosen.empty()) {
                ApplyNewGameExePath(hwnd, chosen, true);
            }
            return 0;
        }
        if (id == kCtrlQuitApp) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    }

    case WM_TIMER:
        if (wParam == kUiTimerId) {
            if (g_gameProc) {
                if (WaitForSingleObject(g_gameProc, 0) == WAIT_OBJECT_0) {
                    HandlePostGameRestore(hwnd);
                }
            }

            bool fireNow = false;
            {
                std::lock_guard<std::mutex> lock(g_netMutex);
                if (g_launchPhase == LaunchPhase::ArmingLaunch && GetTickCount64() >= g_launchFireAtMs) {
                    fireNow = true;
                }
            }
            if (fireNow) {
                ExecuteGameLaunch(hwnd);
            }

            PushStateIfChanged();
        }
        return 0;

    case kTrayMsgId:
        if (lParam == WM_LBUTTONDBLCLK || lParam == WM_RBUTTONUP) {
            ShowWindow(hwnd, SW_SHOW);
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
        }
        return 0;

    case WM_CLOSE:
        MP_LOG_INFO("[UI] WM_CLOSE received");
        if (g_gameProc) {
            ShowWindow(hwnd, g_browserMode ? SW_MINIMIZE : SW_HIDE);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        MP_LOG_INFO("[UI] WM_DESTROY starting cleanup");
        SaveLocalProfileToIni();
        g_shuttingDown.store(true);
        g_httpCmdCv.notify_all();
        KillTimer(hwnd, kUiTimerId);
        RemoveTrayIcon(hwnd);
        g_webServer.Stop();
        CleanupWebView2();
        if (g_wv2LoaderMod) { FreeLibrary(g_wv2LoaderMod); g_wv2LoaderMod = nullptr; g_createWv2Env = nullptr; }
        if (g_browserFont) { DeleteObject(g_browserFont); g_browserFont = nullptr; }
        if (g_brMain) { DeleteObject(g_brMain); g_brMain = nullptr; }
        g_hwnd = nullptr;
        PostQuitMessage(0);
        MP_LOG_INFO("[UI] WM_DESTROY complete");
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int RunClientWindowApp(const ClientLaunchOptions& opts) {
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_opts = opts;
    g_shuttingDown.store(false);
    g_browserMode = false;
    g_modDataInstalled = false;
    Logger::Init(GetModuleHandleA(nullptr), LogLevel::Info);

    Updater::CleanupOldUpdateFiles(GetExeDir());
    if (FileExistsPath(g_opts.gameExe)) {
        const ModInstallResult mr = InstallModDataToGameDir(GetExeDir(), g_opts.gameExe);
        g_modDataInstalled = mr.sourceFound && (mr.failed == 0);
    }

    GameAssets::Init(opts.gameExe);
    const std::string savedLang = LoadSavedLanguageFromIni();
    const std::string prefLang = !savedLang.empty()
        ? savedLang
        : (GameAssets::HasPolishLocOnDisk() ? "pl" : "en");
    Localization::Init(GetExeDir() + "lang", prefLang);
    GameAssets::LoadGameLocale(Localization::GetCurrentLanguage().gameLocFolder);

    Updater::Init(GetExeDir(), opts.gameExe, []() {
        {
            std::lock_guard<std::mutex> lock(g_netMutex);
            ++g_netRev;
        }
        if (g_hwnd && !g_shuttingDown.load()) {
            PostMessageW(g_hwnd, kMsgUpdateChanged, 0, 0);
        }
    });
    Updater::CheckForUpdatesAsync();

    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        g_transport = std::make_unique<EnetTransport>();
        g_playerName = opts.playerName.empty() ? "Player" : opts.playerName;
        g_targetIp   = opts.targetIp.empty() ? "127.0.0.1" : opts.targetIp;
        g_port       = opts.port;
        g_budgetCredits = kDefaultBudgetCredits;
        g_customMode = ArenaPreset::CoopCustomHangar;
        const bool isClientRole = (opts.autoRole == "join");
        g_localFleet = MakeStarterFleet(g_budgetCredits, isClientRole);
        g_fleetUserModified = false;

        PlayerFleetConfig savedFleet{};
        bool loadedHasFleet = false;
        if (LoadLocalProfileFromIni(g_playerName, g_targetIp, g_port, g_budgetCredits, g_customMode, savedFleet, loadedHasFleet)) {
            if (opts.hasCliName && !opts.playerName.empty()) g_playerName = opts.playerName;
            if (opts.hasCliIp && !opts.targetIp.empty())     g_targetIp = opts.targetIp;
            if (opts.hasCliPort)                             g_port = opts.port;
            if (loadedHasFleet && opts.autoRole.empty()) {
                g_localFleet = savedFleet;
                g_fleetUserModified = true;
            }
            MP_LOG_INFO("[PROFILE] Loaded saved profile from sw_mp.ini (name='%s', ip='%s', port=%u, fleet=%s)",
                        g_playerName.c_str(), g_targetIp.c_str(), static_cast<unsigned>(g_port),
                        (loadedHasFleet && opts.autoRole.empty()) ? "RESTORED" : "STARTER");
        }

        g_remoteFleet = MakeStarterFleet(g_budgetCredits, !isClientRole);
        g_localReady = false;
        g_remoteReady = false;
        g_hasRemoteFleet = false;
        g_launchPhase = LaunchPhase::Lobby;
        if (!opts.autoRole.empty()) {
            g_autoRole = opts.autoRole;
            g_autoActionArmed = true;
            g_autoActionAtMs = GetTickCount64() + (opts.autoRole == "join" ? opts.autoDelayMs : 150u);
        }
    }

    const bool startInBrowser = g_opts.forceBrowser || IsRunningUnderWine() || !TryLoadWebView2Loader();
    MP_LOG_INFO("=== StarWolvesMP Client Ready (Lang=%s, Assets=%s, UI=%s, Wine=%s) ===",
                Localization::GetCurrentLanguage().code.c_str(),
                GameAssets::IsDataLoaded() ? "OK" : "NONE",
                startInBrowser ? "Browser" : "WebView2",
                IsRunningUnderWine() ? "YES" : "NO");

    g_netThreadRun.store(true, std::memory_order_release);
    g_netThread = CreateThread(nullptr, 0, PreGameNetThreadProc, nullptr, 0, nullptr);

    WNDCLASSW wc{};
    wc.lpfnWndProc = ClientWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconA(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"StarWolvesMPClientWndW";
    RegisterClassW(&wc);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int availW = std::max(800, static_cast<int>(work.right - work.left) - 16);
    const int availH = std::max(600, static_cast<int>(work.bottom - work.top) - 16);
    const int winW = startInBrowser ? 580 : std::min(kClientW, availW);
    const int winH = startInBrowser ? 250 : std::min(kClientH, availH);
    const int winX = std::clamp(opts.winX, static_cast<int>(work.left), static_cast<int>(work.right) - winW);
    const int winY = std::clamp(opts.winY, static_cast<int>(work.top), static_cast<int>(work.bottom) - winH);

    const DWORD kStyle = startInBrowser
        ? (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE)
        : (WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN | WS_VISIBLE);
    const std::wstring title = Localization::TrFmt("app.title", { Utf8ToWide(opts.playerName) });
    g_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        wc.lpszClassName,
        title.c_str(),
        kStyle,
        winX, winY,
        winW, winH,
        nullptr, nullptr, wc.hInstance, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_netThreadRun.store(false, std::memory_order_release);
    if (g_netThread) {
        WaitForSingleObject(g_netThread, 2000);
        CloseHandle(g_netThread);
        g_netThread = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(g_netMutex);
        if (g_transport) {
            g_transport->Disconnect();
            g_transport.reset();
        }
    }
    if (g_gameProc) {
        CloseHandle(g_gameProc);
        g_gameProc = nullptr;
    }
    Updater::Shutdown();
    GameAssets::Shutdown();
    Logger::Shutdown();
    CoUninitialize();
    return 0;
}

} // namespace swmp
