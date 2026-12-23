#include "CampaignHooks.h"
#include "EscapePodHooks.h"
#include "FleetTransfer.h"
#include "MpHooks.h"
#include "../core/Logger.h"
#include "../core/TextEncoding.h"
#include "../game/ContractCatalog.h"
#include "../game/ContractMail.h"
#include "../game/CoopCampaignSave.h"
#include "../net/MpSession.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace swmp::CampaignHooks {

namespace {

// Verified StarWolves.exe (ImageBase=0x00400000, TS=0x430EFB16) addresses
constexpr uintptr_t kAddrGlobalRoot               = 0x006DA200;
constexpr uintptr_t kAddrLuaState                 = 0x006D9AD4;
constexpr uintptr_t kAddrStartLevel               = 0x00490090;
constexpr uintptr_t kAddrSetState                 = 0x004B5C00;
constexpr uintptr_t kAddrVfsFileExists            = 0x005C8570;
constexpr uintptr_t kAddrStrCstr                  = 0x00451880;
constexpr uintptr_t kAddrShipPushCmd              = 0x005A4AA0;
constexpr uintptr_t kAddrShipGetPilot             = 0x005A1410;
constexpr uintptr_t kAddrShipApplyDamage          = 0x005A31B0;
constexpr uintptr_t kAddrTeamMgrGetPlayerTeam     = 0x00556E10;
constexpr uintptr_t kAddrPlayerTeamGetMotherShip  = 0x00548FE0;
constexpr uintptr_t kAddrListSeek                 = 0x0053D440;
constexpr uintptr_t kAddrModuleSlotGetModule      = 0x004F0FC0;
constexpr uintptr_t kAddrPilotGetSideName         = 0x004E60E0;

using FnStartLevel              = void         (__thiscall*)(void*, const char*, int32_t);
using FnSetState                = int          (__thiscall*)(void*, int32_t);
using FnVfsExists               = int          (__thiscall*)(void*, const char*);
using FnStrCstr                 = const char*  (__thiscall*)(const void*);
using FnShipGetPilot            = void*        (__thiscall*)(void*);
using FnApplyDamage             = float        (__thiscall*)(void*, float, uint32_t, uint32_t, uint32_t, uint32_t);
using FnTeamMgrGetPlayerTeam    = void*        (__thiscall*)(void*);
using FnPlayerTeamGetMS         = void*        (__thiscall*)(void*);
using FnListSeek                = void         (__thiscall*)(void*, int32_t);
using FnModuleSlotGetModule     = void*        (__thiscall*)(void*);
using FnPilotGetSideName        = const void*  (__thiscall*)(void*);

enum class ContractPhase : uint8_t {
    Idle = 0,
    LoadingLevel,
    SpawningFleets,
    Active,
    Completed,
};

struct PendingRemoteLaunch {
    bool active = false;
    std::string contractId;
    std::string levelName;
    uint32_t expectedRevision = 0;
    uint64_t expectedHash = 0;
    ULONGLONG requestedAtMs = 0;
};

bool g_installed = false;
std::mutex g_mutex;
std::mutex g_summaryMutex;
std::atomic<bool> g_contractLevelLoaded{false};
bool g_summaryCacheValid = false;
LobbyCampaignSummary g_summaryCache{};
FILETIME g_summaryWriteTime{};
DWORD g_summaryFileSizeLow = 0;
DWORD g_summaryFileSizeHigh = 0;
ContractPhase g_phase = ContractPhase::Idle;
CoopCampaignSave g_activeSave;
std::wstring g_activeSavePath;
std::string g_activeContractId;
std::string g_activeLevelName;
bool g_activeIsHostSide = true;
bool g_sawLiveEnemyInContract = false;
bool g_sawLiveMothershipInContract = false;
bool g_sawP1MsAlive = false;
bool g_sawP2MsAlive = false;
ULONGLONG g_phaseStartedMs = 0;
ULONGLONG g_lastCheckMs = 0;
int32_t g_lastReportedClientCredits = -1;
int32_t g_lastSentClientCredits = -1;
std::unordered_map<std::string, std::string> g_spawnedHullByPilotId;
std::vector<uint32_t> g_expectedEnemyNetIds;
size_t g_currentWaveIndex = 0;
struct PendingRemoteWave {
    std::string contractId;
    uint32_t waveIndex = 0;
};
std::vector<PendingRemoteWave> g_pendingRemoteWaves;
uint32_t g_pendingRemoteSaveRev = 0;
uint64_t g_pendingRemoteSaveHash = 0;
PendingRemoteLaunch g_pendingRemoteLaunch{};

void InvalidateLobbySummaryCache() {
    std::lock_guard<std::mutex> lock(g_summaryMutex);
    g_summaryCacheValid = false;
}

bool IsAutomatedTestMode();

CoopCampaignSave CreateNewCampaignSaveForSession() {
    if (IsAutomatedTestMode()) {
        return CreateStarterCampaignSave("coop_mvp_01", "Player1", "Player2");
    }
    const SessionSnapshot snap = MpSession::GetSnapshot();
    const std::string p1 = snap.playerName.empty() ? "Player1" : snap.playerName;
    const std::string p2 = snap.remotePlayerName.empty() ? "Player2" : snap.remotePlayerName;
    return CreateStarterCampaignSave(GenerateUniqueCampaignId(p1, p2), p1, p2);
}

void BroadcastSaveToClient(const CoopCampaignSave& save, bool allowInLobby = false) {
    if (!allowInLobby && !MpSession::IsHostSyncActive()) return;
    if (allowInLobby && !MpSession::IsConnectedAtomic()) return;
    const std::string blob = SerializeCoopCampaignSave(save);
    MsgCampaignSaveHeader hdr{};
    hdr.revision = save.revision;
    hdr.lastSyncedRevision = save.lastSyncedRevision;
    hdr.contentHash = ComputeCampaignContentHash(save);
    hdr.totalBytes = static_cast<uint32_t>(blob.size());
    std::strncpy(hdr.campaignId, save.campaignId.c_str(), sizeof(hdr.campaignId) - 1);
    MpSession::SendCampaignSaveHeader(hdr);
    MpSession::SendCampaignSaveBlob(save.revision, blob);
}

bool IsGameWindowFocused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    return fgPid == GetCurrentProcessId();
}

bool EnsureDirectoryOk(const std::string& path) {
    if (CreateDirectoryA(path.c_str(), nullptr)) return true;
    const DWORD err = GetLastError();
    return err == ERROR_ALREADY_EXISTS;
}

bool FileExistsA(const std::string& path) {
    const DWORD attr = GetFileAttributesA(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool EqualsIgnoreCase(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool EqualsIgnoreCaseStr(const std::string& a, const std::string& b) {
    return EqualsIgnoreCase(a.c_str(), b.c_str());
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string EscapeLuaString(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '\\' || ch == '"') out.push_back('\\');
        out.push_back(ch);
    }
    return out;
}

std::wstring GetDllDirectoryPath() {
    HMODULE hm = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&Install),
        &hm);
    wchar_t buf[MAX_PATH] = {};
    if (hm && GetModuleFileNameW(hm, buf, MAX_PATH) > 0) {
        wchar_t* slash = wcsrchr(buf, L'\\');
        if (slash) {
            *slash = L'\0';
            return std::wstring(buf);
        }
    }
    return L".";
}

bool WriteTextFileAtomicA(const std::string& path, const char* content) {
    if (!content) return false;
    const std::string tmpPath = path + ".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        const size_t len = std::strlen(content);
        ofs.write(content, static_cast<std::streamsize>(len));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    if (!MoveFileExA(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(tmpPath.c_str());
        return false;
    }
    return true;
}

bool EnsureContractLevelFiles() {
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0) {
        return false;
    }
    std::string exeDir(exePath);
    const size_t slash = exeDir.find_last_of("\\/");
    if (slash == std::string::npos) return false;
    exeDir.resize(slash);

    const std::string dirData      = exeDir + "\\DATA";
    const std::string dirScripts   = dirData + "\\Scripts";
    const std::string dirGui       = dirData + "\\GUI";
    const std::string dirSplash    = dirGui + "\\Splash";
    const std::string dirPreCache  = dirData + "\\PreCache";
    const std::string dirLoc       = dirData + "\\LocData";
    const std::string dirLocPl     = dirLoc + "\\Polish";
    const std::string dirLocEn     = dirLoc + "\\English";

    bool dirsOk = true;
    dirsOk &= EnsureDirectoryOk(dirData);
    dirsOk &= EnsureDirectoryOk(dirScripts);
    dirsOk &= EnsureDirectoryOk(dirGui);
    dirsOk &= EnsureDirectoryOk(dirSplash);
    dirsOk &= EnsureDirectoryOk(dirPreCache);
    dirsOk &= EnsureDirectoryOk(dirLoc);
    dirsOk &= EnsureDirectoryOk(dirLocPl);
    dirsOk &= EnsureDirectoryOk(dirLocEn);
    if (!dirsOk) {
        MP_LOG_ERROR("[CAMPAIGN] Failed to create contract directories under '%s'", dirData.c_str());
    }

    static constexpr const char* kSplashSpl =
        "[SystemInformation]\r\n"
        "systems_count = 0\r\n";
    static constexpr const char* kPreCacheTxt =
        "PRIORITY    FORMAT WIDTH HEIGHT MIPCNT MAXRFC ZERORFC LIFETIME SIZE Kb NAME\r\n";
    static constexpr const char* kLevelLst =
        "sys_IncludeFileList =\r\n"
        "{\r\n"
        "\t\"mission.script\"\r\n"
        "}\r\n";

    static constexpr const char* kScript01 =
        "-- StarWolvesMP Co-op Contract 01: Oczyszczenie Szlaku Korynt\r\n"
        "MP_CONTRACT_TAG = \"coop_contract_01\";\r\n"
        "MP_CONTRACT_SPAWNED = 0;\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"GreenBlue.env\");\r\n\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(480, 35, 360), Vector3(0.0, -0.4, -1.0));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-420, 25, 300), Vector3(0.5, -0.3, -0.8));\r\n"
        "LoadCloud(\"as_round_m.cld\", Vector3(360, -15, -240), Vector3(-0.4, 0.2, 0.9));\r\n\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, 620), Vector3(0, 0, -1));\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, -620), Vector3(0, 0, 1));\r\n\r\n"
        "c1_st_mine = CreateCarcass(\"Mining_station\", Vector3(420, 10, 60), Vector3(-1, 0, 0.3));\r\n"
        "c1_cargo1  = CreateCarcass(\"CargoModule_01\", Vector3(380, -6, 90), Vector3(-0.8, 0, 0.5));\r\n"
        "c1_buoy1   = CreateCarcass(\"buoy_1\", Vector3(340, 0, 60), Vector3(0, 1, 0));\r\n"
        "c1_wreck1  = CreateCarcass(\"Broken_station\", Vector3(-360, -15, 280), Vector3(0.6, 0.1, -0.7));\r\n\r\n"
        "CreateNavPoint(\"Szlak Korynt\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n"
        "CreateNavPoint(\"Kopalnia Korynt\", Vector3(420, 10, 60), \"nav_Mining_station.dds\", RGB(160, 220, 160), c1_st_mine);\r\n"
        "CreateNavPoint(\"Wrakowisko\", Vector3(-360, -15, 280), \"nav_Broken_station.dds\", RGB(220, 180, 110), c1_wreck1);\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Ally_Team = CreateTeam(\"MP_Ally_Team\");\r\n"
        "Ally_Group = Ally_Team:CreateGroup(\"MP_Ally_Group\");\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Ally_Team, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Ally_Team, Player_Team, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Player_Group, Ally_Group, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Ally_Group, Player_Group, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Ally_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Ally_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Ally_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Ally_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_17\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_5\");\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    static constexpr const char* kScript02 =
        "-- StarWolvesMP Co-op Contract 02: Szturm na Posterunek Piratow\r\n"
        "MP_CONTRACT_TAG = \"coop_contract_02\";\r\n"
        "MP_CONTRACT_SPAWNED = 0;\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"DarkOrange.env\");\r\n\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(-460, 40, 420), Vector3(0.3, -0.3, -0.9));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(420, -25, 380), Vector3(-0.5, 0.2, -0.8));\r\n"
        "LoadCloud(\"as_round_l.cld\", Vector3(0, 10, 560), Vector3(0.2, 0.1, -0.9));\r\n\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, -620), Vector3(0, 0, 1));\r\n\r\n"
        "c2_outpost = CreateCarcass(\"Pirate_station2\", Vector3(0, 0, 540), Vector3(0, 0, -1));\r\n"
        "c2_ast1    = CreateCarcass(\"Asteroid_01\", Vector3(-220, 18, 490), Vector3(0.5, 0.2, -0.8));\r\n"
        "c2_ast2    = CreateCarcass(\"Asteroid_06\", Vector3(240, -15, 510), Vector3(-0.4, 0.6, 0.5));\r\n"
        "c2_ast3    = CreateCarcass(\"Asteroid_10\", Vector3(-160, -22, 610), Vector3(0.3, -0.5, 0.7));\r\n"
        "c2_buoy1   = CreateCarcass(\"buoy_1\", Vector3(0, 0, 340), Vector3(0, 1, 0));\r\n\r\n"
        "CreateNavPoint(\"Posterunek Piratow\", Vector3(0, 0, 540), \"nav_default.dds\", RGB(255, 90, 70), c2_outpost);\r\n"
        "CreateNavPoint(\"Strefa Zbiorki\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Ally_Team = CreateTeam(\"MP_Ally_Team\");\r\n"
        "Ally_Group = Ally_Team:CreateGroup(\"MP_Ally_Group\");\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Ally_Team, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Ally_Team, Player_Team, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Player_Group, Ally_Group, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Ally_Group, Player_Group, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Ally_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Ally_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Ally_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Ally_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_18\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_1\");\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    static constexpr const char* kLoc01Pl =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_01_name\t=\tKontrakt 1: Szlak Korynt\r\n"
        "#M_coop_contract_01_sector\t=\tKorynt\r\n"
        "#M_coop_contract_01_system\t=\tKorynt\r\n"
        "#M_coop_contract_01_short_desc\t=\tOczyszczenie szlaku handlowego Korynt.\r\n"
        "#M_coop_contract_01_desc\t=\tPiraci zablokowali szlak handlowy w sektorze Korynt.\r\n";
    static constexpr const char* kLoc01En =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_01_name\t=\tContract 1: Corinth Route\r\n"
        "#M_coop_contract_01_sector\t=\tCorinth\r\n"
        "#M_coop_contract_01_system\t=\tCorinth\r\n"
        "#M_coop_contract_01_short_desc\t=\tClear the Corinth trade route.\r\n"
        "#M_coop_contract_01_desc\t=\tPirates blocked the Corinth trade route.\r\n";

    static constexpr const char* kLoc02Pl =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_02_name\t=\tKontrakt 2: Posterunek Piratow\r\n"
        "#M_coop_contract_02_sector\t=\tCzerwona Rubiez\r\n"
        "#M_coop_contract_02_system\t=\tCzerwona Rubiez\r\n"
        "#M_coop_contract_02_short_desc\t=\tSzturm na posterunek piratow.\r\n"
        "#M_coop_contract_02_desc\t=\tWyeliminuj obrone posterunku piratow.\r\n";
    static constexpr const char* kLoc02En =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_02_name\t=\tContract 2: Pirate Outpost\r\n"
        "#M_coop_contract_02_sector\t=\tRed Frontier\r\n"
        "#M_coop_contract_02_system\t=\tRed Frontier\r\n"
        "#M_coop_contract_02_short_desc\t=\tAssault the pirate outpost.\r\n"
        "#M_coop_contract_02_desc\t=\tEliminate the pirate outpost defenders.\r\n";

    auto writeIfMissing = [](const std::string& path, const char* content) -> bool {
        if (FileExistsA(path)) return true;
        if (!WriteTextFileAtomicA(path, content)) {
            MP_LOG_ERROR("[CAMPAIGN] Failed to write contract asset '%s'", path.c_str());
            return false;
        }
        return true;
    };

    auto writeIfChanged = [](const std::string& path, const char* content) -> bool {
        if (!content) return false;
        const size_t len = std::strlen(content);
        {
            std::ifstream ifs(path, std::ios::binary | std::ios::ate);
            if (ifs.is_open()) {
                const std::streamoff size = ifs.tellg();
                if (size >= 0 && static_cast<size_t>(size) == len) {
                    std::string existing(len, '\0');
                    ifs.seekg(0, std::ios::beg);
                    if (len == 0 || (ifs.read(existing.data(), static_cast<std::streamsize>(len)) &&
                                     std::memcmp(existing.data(), content, len) == 0)) {
                        return true;
                    }
                }
            }
        }
        if (!WriteTextFileAtomicA(path, content)) {
            MP_LOG_ERROR("[CAMPAIGN] Failed to write contract asset '%s'", path.c_str());
            return false;
        }
        return true;
    };

    auto writeOne = [&](const char* id, const char* script, const char* locPl, const char* locEn,
                        bool overwriteIfChanged = false) -> bool {
        const std::string dir = dirScripts + "\\" + id;
        bool ok = EnsureDirectoryOk(dir);
        if (!ok) {
            MP_LOG_ERROR("[CAMPAIGN] Failed to create contract script dir '%s'", dir.c_str());
        }
        auto writeFile = [&](const std::string& path, const char* content) -> bool {
            return overwriteIfChanged ? writeIfChanged(path, content) : writeIfMissing(path, content);
        };
        ok &= writeFile(dir + "\\level.lst", kLevelLst);
        ok &= writeFile(dir + "\\mission.script", script);
        ok &= writeFile(dirSplash + "\\" + id + ".spl", kSplashSpl);
        ok &= writeFile(dirPreCache + "\\" + id + ".txtcache", kPreCacheTxt);
        ok &= writeFile(dirLocPl + "\\" + id + ".loc", locPl);
        ok &= writeFile(dirLocEn + "\\" + id + ".loc", locEn);
        return ok;
    };

    static constexpr const char* kScriptRec =
        "-- StarWolvesMP Co-op Contract Recovery: Patrol Zabezpieczajacy\r\n"
        "MP_CONTRACT_TAG = \"coop_contract_recovery\";\r\n"
        "MP_CONTRACT_SPAWNED = 0;\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"Blue.env\");\r\n\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(440, 30, 320), Vector3(0.0, -0.4, -1.0));\r\n"
        "LoadCloud(\"cl_round_m.cld\", Vector3(-380, 20, 260), Vector3(0.5, -0.3, -0.8));\r\n\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, 620), Vector3(0, 0, -1));\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, -620), Vector3(0, 0, 1));\r\n\r\n"
        "cr_buoy1  = CreateCarcass(\"buoy_1\", Vector3(240, 0, 120), Vector3(0, 1, 0));\r\n"
        "cr_ast1   = CreateCarcass(\"Asteroid_01\", Vector3(-280, 12, 260), Vector3(0.4, 0.2, -0.8));\r\n"
        "cr_wreck1 = CreateCarcass(\"Broken_station\", Vector3(360, -10, 310), Vector3(-0.6, 0.1, -0.7));\r\n\r\n"
        "CreateNavPoint(\"Strefa Patrolu\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n"
        "CreateNavPoint(\"Wrakowisko\", Vector3(360, -10, 310), \"nav_Broken_station.dds\", RGB(220, 180, 110), cr_wreck1);\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Ally_Team = CreateTeam(\"MP_Ally_Team\");\r\n"
        "Ally_Group = Ally_Team:CreateGroup(\"MP_Ally_Group\");\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Ally_Team, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Ally_Team, Player_Team, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Player_Group, Ally_Group, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Ally_Group, Player_Group, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Ally_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Ally_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Ally_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Ally_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_17\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_5\");\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    static constexpr const char* kScriptDebt =
        "-- StarWolvesMP Co-op Contract Debt: Splata Dlugu u Gwiezdnych Wilkow\r\n"
        "MP_CONTRACT_TAG = \"coop_contract_debt\";\r\n"
        "MP_CONTRACT_SPAWNED = 0;\r\n"
        "InitMap(2400, 2400, 10, 100);\r\n"
        "InitEnvironment(\"Red.env\");\r\n\r\n"
        "LoadCloud(\"cl_round_l.cld\", Vector3(-420, 35, 390), Vector3(0.3, -0.3, -0.9));\r\n"
        "LoadCloud(\"as_round_l.cld\", Vector3(120, 12, 540), Vector3(0.2, 0.1, -0.9));\r\n\r\n"
        "CreatePortal(\"Portal\", \" \", Vector3(0, 0, -620), Vector3(0, 0, 1));\r\n\r\n"
        "cd_outpost = CreateCarcass(\"Pirate_station2\", Vector3(0, 0, 560), Vector3(0, 0, -1));\r\n"
        "cd_ast1    = CreateCarcass(\"Asteroid_01\", Vector3(-240, 18, 460), Vector3(0.5, 0.2, -0.8));\r\n"
        "cd_ast2    = CreateCarcass(\"Asteroid_06\", Vector3(250, -15, 480), Vector3(-0.4, 0.6, 0.5));\r\n"
        "cd_buoy1   = CreateCarcass(\"buoy_1\", Vector3(0, 0, 300), Vector3(0, 1, 0));\r\n\r\n"
        "CreateNavPoint(\"Eskadra Wilkow\", Vector3(0, 0, 560), \"nav_default.dds\", RGB(255, 80, 70), cd_outpost);\r\n"
        "CreateNavPoint(\"Strefa Zbiorki\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n\r\n"
        "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
        "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
        "Ally_Team = CreateTeam(\"MP_Ally_Team\");\r\n"
        "Ally_Group = Ally_Team:CreateGroup(\"MP_Ally_Group\");\r\n"
        "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
        "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
        "SetInitTeamRelation(Player_Team, Ally_Team, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Ally_Team, Player_Team, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Player_Group, Ally_Group, RELATION_FRIEND);\r\n"
        "SetGroupRelation(Ally_Group, Player_Group, RELATION_FRIEND);\r\n"
        "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Ally_Team, Enemy_Team, RELATION_WAR);\r\n"
        "SetInitTeamRelation(Enemy_Team, Ally_Team, RELATION_WAR);\r\n"
        "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Ally_Group, Enemy_Group, RELATION_WAR);\r\n"
        "SetGroupRelation(Enemy_Group, Ally_Group, RELATION_WAR);\r\n\r\n"
        "AddMusicToPlayList(\"Ambient_18\");\r\n"
        "StartPlayList();\r\n"
        "AddMusicToBattlePlayList(\"Battle_1\");\r\n\r\n"
        "function Case_Eject(pilot)\r\n"
        "  local side = pilot:GetSide()\r\n"
        "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
        "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
        "  end\r\n"
        "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
        "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
        "end\r\n\r\n"
        "function OnStartGame()\r\n"
        "end\r\n";

    static constexpr const char* kLocRecPl =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_recovery_name\t=\tPatrol Zabezpieczajacy\r\n"
        "#M_coop_contract_recovery_sector\t=\tKorynt\r\n"
        "#M_coop_contract_recovery_system\t=\tKorynt\r\n"
        "#M_coop_contract_recovery_short_desc\t=\tLatwy kontrakt ratunkowy.\r\n"
        "#M_coop_contract_recovery_desc\t=\tUsun trzech zwiadowcow piratow ze szlaku handlowego.\r\n";
    static constexpr const char* kLocRecEn =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_recovery_name\t=\tSecurity Patrol\r\n"
        "#M_coop_contract_recovery_sector\t=\tCorinth\r\n"
        "#M_coop_contract_recovery_system\t=\tCorinth\r\n"
        "#M_coop_contract_recovery_short_desc\t=\tEasy recovery contract.\r\n"
        "#M_coop_contract_recovery_desc\t=\tClear three pirate scouts from the trade lane.\r\n";

    static constexpr const char* kLocDebtPl =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_debt_name\t=\tSplata Dlugu: Eskadra Wilkow\r\n"
        "#M_coop_contract_debt_sector\t=\tCzerwona Rubiez\r\n"
        "#M_coop_contract_debt_system\t=\tCzerwona Rubiez\r\n"
        "#M_coop_contract_debt_short_desc\t=\tZlecenie zerujace caly dlug.\r\n"
        "#M_coop_contract_debt_desc\t=\tPokonaj eskadre piratow, aby wyzerowac dlug u Gwiezdnych Wilkow.\r\n";
    static constexpr const char* kLocDebtEn =
        "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
        "#M_coop_contract_debt_name\t=\tDebt Repayment: Wolf Squadron\r\n"
        "#M_coop_contract_debt_sector\t=\tRed Frontier\r\n"
        "#M_coop_contract_debt_system\t=\tRed Frontier\r\n"
        "#M_coop_contract_debt_short_desc\t=\tClears all debt upon victory.\r\n"
        "#M_coop_contract_debt_desc\t=\tDefeat the pirate squadron to wipe your debt with the Star Wolves.\r\n";

    bool allOk = writeOne("coop_contract_01", kScript01, kLoc01Pl, kLoc01En);
    allOk &= writeOne("coop_contract_02", kScript02, kLoc02Pl, kLoc02En);
    allOk &= writeOne("coop_contract_recovery", kScriptRec, kLocRecPl, kLocRecEn);
    allOk &= writeOne("coop_contract_debt", kScriptDebt, kLocDebtPl, kLocDebtEn);

    for (const auto& c : GetContractCatalog()) {
        if (EqualsIgnoreCaseStr(c.contractId, "coop_contract_01") ||
            EqualsIgnoreCaseStr(c.contractId, "coop_contract_02") ||
            EqualsIgnoreCaseStr(c.contractId, "coop_contract_recovery") ||
            EqualsIgnoreCaseStr(c.contractId, "coop_contract_debt")) {
            continue;
        }
        const std::string env = (c.environmentFile && c.environmentFile[0]) ? c.environmentFile : "GreenBlue.env";
        const std::string secPl = (c.sectorNamePl && c.sectorNamePl[0]) ? c.sectorNamePl : "Korynt";
        const std::string secEn = (c.sectorNameEn && c.sectorNameEn[0]) ? c.sectorNameEn : "Corinth";
        std::string script =
            "-- StarWolvesMP Co-op Contract: " + c.contractId + "\r\n"
            "MP_CONTRACT_TAG = \"" + EscapeLuaString(c.levelName) + "\";\r\n"
            "MP_CONTRACT_SPAWNED = 0;\r\n"
            "InitMap(2400, 2400, 10, 100);\r\n"
            "InitEnvironment(\"" + EscapeLuaString(env) + "\");\r\n\r\n"
            "LoadCloud(\"cl_round_l.cld\", Vector3(-420, 35, 390), Vector3(0.3, -0.3, -0.9));\r\n"
            "LoadCloud(\"cl_round_m.cld\", Vector3(420, -25, 360), Vector3(-0.5, 0.2, -0.8));\r\n"
            "LoadCloud(\"as_round_m.cld\", Vector3(0, 10, 520), Vector3(0.2, 0.1, -0.9));\r\n\r\n"
            "CreatePortal(\"Portal\", \" \", Vector3(0, 0, 620), Vector3(0, 0, -1));\r\n"
            "CreatePortal(\"Portal\", \" \", Vector3(0, 0, -620), Vector3(0, 0, 1));\r\n\r\n"
            "gen_buoy1 = CreateCarcass(\"buoy_1\", Vector3(240, 0, 120), Vector3(0, 1, 0));\r\n"
            "gen_ast1  = CreateCarcass(\"Asteroid_01\", Vector3(-280, 12, 260), Vector3(0.4, 0.2, -0.8));\r\n"
            "gen_wreck = CreateCarcass(\"Broken_station\", Vector3(360, -10, 320), Vector3(-0.6, 0.1, -0.7));\r\n\r\n"
            "CreateNavPoint(\"" + EscapeLuaString(secPl) + "\", Vector3(0, 0, 0), \"nav_default.dds\", RGB(90, 240, 150));\r\n"
            "CreateNavPoint(\"Wrakowisko\", Vector3(360, -10, 320), \"nav_Broken_station.dds\", RGB(220, 180, 110), gen_wreck);\r\n\r\n"
            "Player_Team = CreateTeam(PLAYER_TEAM);\r\n"
            "Player_Group = Player_Team:CreateGroup(PLAYER_GROUP);\r\n"
            "Ally_Team = CreateTeam(\"MP_Ally_Team\");\r\n"
            "Ally_Group = Ally_Team:CreateGroup(\"MP_Ally_Group\");\r\n"
            "Enemy_Team = CreateTeam(\"MP_Enemy_Team\");\r\n"
            "Enemy_Group = Enemy_Team:CreateGroup(\"MP_Enemy_Group\");\r\n"
            "SetInitTeamRelation(Player_Team, Ally_Team, RELATION_FRIEND);\r\n"
            "SetInitTeamRelation(Ally_Team, Player_Team, RELATION_FRIEND);\r\n"
            "SetGroupRelation(Player_Group, Ally_Group, RELATION_FRIEND);\r\n"
            "SetGroupRelation(Ally_Group, Player_Group, RELATION_FRIEND);\r\n"
            "SetInitTeamRelation(Player_Team, Enemy_Team, RELATION_WAR);\r\n"
            "SetInitTeamRelation(Enemy_Team, Player_Team, RELATION_WAR);\r\n"
            "SetInitTeamRelation(Ally_Team, Enemy_Team, RELATION_WAR);\r\n"
            "SetInitTeamRelation(Enemy_Team, Ally_Team, RELATION_WAR);\r\n"
            "SetGroupRelation(Player_Group, Enemy_Group, RELATION_WAR);\r\n"
            "SetGroupRelation(Enemy_Group, Player_Group, RELATION_WAR);\r\n"
            "SetGroupRelation(Ally_Group, Enemy_Group, RELATION_WAR);\r\n"
            "SetGroupRelation(Enemy_Group, Ally_Group, RELATION_WAR);\r\n\r\n"
            "AddMusicToPlayList(\"Ambient_18\");\r\n"
            "StartPlayList();\r\n"
            "AddMusicToBattlePlayList(\"Battle_5\");\r\n\r\n"
            "mp_dlg_queue = {};\r\n"
            "mp_dlg_idx = 0;\r\n"
            "function MP_DialogNext()\r\n"
            "  mp_dlg_idx = mp_dlg_idx + 1;\r\n"
            "  local item = mp_dlg_queue[mp_dlg_idx];\r\n"
            "  if item and item[1] then item[1]:Message(item[2], item[3], \"MP_DialogNext\"); end\r\n"
            "end\r\n"
            "function MP_PlayDialog(lines)\r\n"
            "  mp_dlg_queue = lines or {};\r\n"
            "  mp_dlg_idx = 0;\r\n"
            "  MP_DialogNext();\r\n"
            "end\r\n\r\n"
            "function Case_Eject(pilot)\r\n"
            "  local side = pilot:GetSide()\r\n"
            "  if side == \"Player\" or side == \"MP_Ally_Team\" then\r\n"
            "    if pilot:HavePerk(\"AI\") == TRUE then return 3 else return 1 end\r\n"
            "  end\r\n"
            "  if pilot:HavePerk(\"AI\") or pilot:HavePerk(\"Alien\") then return 2 end\r\n"
            "  if RANDF(100) < 30 then return 1 else return 2 end\r\n"
            "end\r\n\r\n"
            "function OnStartGame()\r\n"
            "end\r\n";

        const std::string locPl =
            "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
            "#M_" + c.contractId + "_name\t=\t" + c.title + "\r\n"
            "#M_" + c.contractId + "_sector\t=\t" + secPl + "\r\n"
            "#M_" + c.contractId + "_system\t=\t" + secPl + "\r\n"
            "#M_" + c.contractId + "_short_desc\t=\t" + c.briefing + "\r\n"
            "#M_" + c.contractId + "_desc\t=\t" + c.briefing + "\r\n";
        std::string titleEn = c.contractId;
        std::string bodyEn = c.briefing;
        for (const auto& mail : GetDefaultContractMails()) {
            if (EqualsIgnoreCaseStr(mail.contractId, c.contractId)) {
                if (!mail.titleEn.empty()) titleEn = mail.titleEn;
                if (!mail.bodyEn.empty()) bodyEn = mail.bodyEn;
                break;
            }
        }
        const std::string locEn =
            "LOCALE_FILE\r\nFILETYPE STANDART\r\n"
            "#M_" + c.contractId + "_name\t=\t" + titleEn + "\r\n"
            "#M_" + c.contractId + "_sector\t=\t" + secEn + "\r\n"
            "#M_" + c.contractId + "_system\t=\t" + secEn + "\r\n"
            "#M_" + c.contractId + "_short_desc\t=\t" + bodyEn + "\r\n"
            "#M_" + c.contractId + "_desc\t=\t" + bodyEn + "\r\n";

        const std::string scriptCp1250 = Utf8ToCp1250(script);
        const std::string locPlCp1250 = Utf8ToCp1250(locPl);
        allOk &= writeOne(c.levelName.c_str(), scriptCp1250.c_str(), locPlCp1250.c_str(), locEn.c_str(), true);
    }
    return allOk;
}

bool IsLuaStateAliveSEH() {
    __try {
        return *reinterpret_cast<void* const*>(kAddrLuaState) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool VfsFileExistsSEH(const char* path) {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        if (!root) return false;
        void* vfs = *reinterpret_cast<void* const*>(root + 0x08);
        if (!vfs) return false;
        return reinterpret_cast<FnVfsExists>(kAddrVfsFileExists)(vfs, path) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool LoadNamedLevelSEH(const char* levelName) {
    if (!levelName || levelName[0] == '\0') return false;
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        void* wm = root ? *reinterpret_cast<void* const*>(root) : nullptr;
        if (!wm) return false;
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x16C) = 1u;
        reinterpret_cast<FnStartLevel>(kAddrStartLevel)(wm, levelName, 1);
        *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(wm) + 0x1B4) = 0u;
        reinterpret_cast<FnSetState>(kAddrSetState)(reinterpret_cast<uint8_t*>(wm) + 0x11C, 0x0A);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t GetCarcassListHeadSEH() {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        const uintptr_t sceneMgr = root ? *reinterpret_cast<const uintptr_t*>(root + 0x18) : 0u;
        const uintptr_t head = sceneMgr ? *reinterpret_cast<const uintptr_t*>(sceneMgr + 0x24) : 0u;
        return head ? *reinterpret_cast<const uintptr_t*>(head + 0x08) : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

bool TryStepCarcassNodeSEH(uintptr_t node, uintptr_t& outCarcass, uintptr_t& outNext) {
    __try {
        if (!node) return false;
        const uintptr_t item = *reinterpret_cast<const uintptr_t*>(node + 0x00);
        if (!item) return false;
        outCarcass = item - 8u;
        outNext = *reinterpret_cast<const uintptr_t*>(node + 0x08);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CopySafeCstr(const char* src, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    __try {
        size_t i = 0;
        for (; i + 1 < cap && src[i] != '\0'; ++i) dst[i] = src[i];
        dst[i] = '\0';
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

void ReadEngineStringSEH(const void* strPtr, char* dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!strPtr) return;
    __try {
        const char* s = reinterpret_cast<FnStrCstr>(kAddrStrCstr)(strPtr);
        if (s) CopySafeCstr(s, dst, cap);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
    }
}

bool IsShipCarcassSEH(void* ptr) {
    if (!ptr) return false;
    __try {
        const auto* b = reinterpret_cast<const uint8_t*>(ptr);
        const uintptr_t q = *reinterpret_cast<const uintptr_t*>(b + 0x4C0);
        return q && *reinterpret_cast<const uintptr_t*>(q + 0x10) == kAddrShipPushCmd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsCarcassAliveAndNotDyingSEH(void* ptr) {
    if (!ptr) return false;
    __try {
        const auto* b = reinterpret_cast<const uint8_t*>(ptr);
        return *reinterpret_cast<const uint32_t*>(b + 0x20) == 0u &&
               *reinterpret_cast<const uint32_t*>(b + 0x510) == 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* FindCarcassByExactNameSEH(const char* name) {
    if (!name || !name[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    for (int g = 0; node && g < 4096; ++g) {
        uintptr_t c = 0, next = 0;
        if (!TryStepCarcassNodeSEH(node, c, next)) break;
        if (c) {
            char buf[64] = {};
            ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(c) + 0x9C, buf, sizeof(buf));
            if (std::strcmp(buf, name) == 0) {
                return reinterpret_cast<void*>(c);
            }
        }
        node = next;
    }
    return nullptr;
}

void* FindShipAndPilotByIdSEH(const char* pilotId, void** outPilot) {
    if (outPilot) *outPilot = nullptr;
    if (!pilotId || !pilotId[0]) return nullptr;
    uintptr_t node = GetCarcassListHeadSEH();
    for (int g = 0; node && g < 4096; ++g) {
        uintptr_t c = 0, next = 0;
        if (!TryStepCarcassNodeSEH(node, c, next)) break;
        void* ship = reinterpret_cast<void*>(c);
        if (ship && IsShipCarcassSEH(ship)) {
            void* pilot = nullptr;
            __try {
                pilot = reinterpret_cast<FnShipGetPilot>(kAddrShipGetPilot)(ship);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                pilot = nullptr;
            }
            if (pilot) {
                char pid[128] = {};
                ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(pilot) + 0x9C, pid, sizeof(pid));
                if (EqualsIgnoreCase(pid, pilotId)) {
                    if (outPilot) *outPilot = pilot;
                    return ship;
                }
            }
        }
        node = next;
    }
    return nullptr;
}

bool ReadLocalPlayerCreditsSEH(int32_t& outCredits) {
    outCredits = 0;
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        void* teamMgr = root ? *reinterpret_cast<void* const*>(root + 0x4C) : nullptr;
        void* team = teamMgr ? reinterpret_cast<FnTeamMgrGetPlayerTeam>(kAddrTeamMgrGetPlayerTeam)(teamMgr) : nullptr;
        if (!team) return false;
        outCredits = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(team) + 0x10C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WriteLocalPlayerCreditsSEH(int32_t credits) {
    __try {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(kAddrGlobalRoot);
        void* teamMgr = root ? *reinterpret_cast<void* const*>(root + 0x4C) : nullptr;
        void* team = teamMgr ? reinterpret_cast<FnTeamMgrGetPlayerTeam>(kAddrTeamMgrGetPlayerTeam)(teamMgr) : nullptr;
        if (!team) return false;
        *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(team) + 0x10C) = credits;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShipHasMountedModuleSEH(void* ship, const char* targetMod) {
    if (!ship || !targetMod || !targetMod[0]) return false;
    __try {
        auto* bytes = reinterpret_cast<uint8_t*>(ship);
        auto fnSeek = reinterpret_cast<FnListSeek>(kAddrListSeek);
        auto fnGetMod = reinterpret_cast<FnModuleSlotGetModule>(kAddrModuleSlotGetModule);
        void* holders = bytes + 0xDE8;
        const int32_t hCount = std::clamp(*reinterpret_cast<const int32_t*>(bytes + 0xDF0), 0, 32);
        for (int32_t hi = 0; hi < hCount; ++hi) {
            fnSeek(holders, hi);
            void* hNode = *reinterpret_cast<void**>(bytes + 0xDE8 + 0x0C);
            void* holder = hNode ? *reinterpret_cast<void**>(hNode) : nullptr;
            if (!holder) continue;
            auto* hBytes = reinterpret_cast<uint8_t*>(holder);
            void* slots = hBytes + 0x3C;
            const int32_t sCount = std::clamp(*reinterpret_cast<const int32_t*>(hBytes + 0x44), 0, 32);
            for (int32_t si = 0; si < sCount; ++si) {
                fnSeek(slots, si);
                void* sNode = *reinterpret_cast<void**>(hBytes + 0x3C + 0x0C);
                void* slot = sNode ? *reinterpret_cast<void**>(sNode) : nullptr;
                if (!slot) continue;
                void* mod = fnGetMod(slot);
                if (!mod) continue;
                char name[64] = {};
                ReadEngineStringSEH(reinterpret_cast<const uint8_t*>(mod) + 0x9C, name, sizeof(name));
                if (EqualsIgnoreCase(name, targetMod)) {
                    return true;
                }
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyShipDamageSEH(void* ship, float dmg, uint32_t dmgType) {
    if (!ship) return;
    __try {
        reinterpret_cast<FnApplyDamage>(kAddrShipApplyDamage)(ship, dmg, dmgType, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void OnCampaignPilotPermadeath(uint8_t ownerTeam, const char* pilotId) {
    if (!pilotId || !pilotId[0]) return;
    std::wstring path;
    CoopCampaignSave saveCopy{};
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // Host is authoritative for campaign save revisions; clients wait for synced save.
        if (g_phase != ContractPhase::Active || !g_activeIsHostSide || g_activeSavePath.empty()) return;
        FleetProfile& fleet = (ownerTeam == 2u) ? g_activeSave.player2Fleet : g_activeSave.player1Fleet;
        for (auto& p : fleet.pilots) {
            if (EqualsIgnoreCaseStr(p.pilotId, pilotId)) {
                if (!p.dead) {
                    p.dead = true;
                    changed = true;
                }
                if (MarkMercenaryDead(g_activeSave.mercenaryPool, p.pilotId)) {
                    changed = true;
                }
                break;
            }
        }
        if (!changed) return;
        ++fleet.revision;
        ++g_activeSave.revision;
        g_activeSave.lastSyncedRevision = g_activeSave.revision;
        saveCopy = g_activeSave;
        path = g_activeSavePath;
    }
    if (SaveCoopCampaignToFile(path, saveCopy)) {
        BroadcastSaveToClient(saveCopy);
        MP_LOG_INFO("[CAMPAIGN] Immediate permadeath recorded rev=%u for team=%u pilot='%s' (%ls)",
                    saveCopy.revision, ownerTeam, pilotId, path.c_str());
    } else {
        MP_LOG_ERROR("[CAMPAIGN] Failed to persist permadeath rev=%u for team=%u pilot='%s' (%ls)",
                     saveCopy.revision, ownerTeam, pilotId, path.c_str());
    }
}

void RestoreKnownXmlHulls(FleetProfile& fp) {
    auto fix = [](std::string& hull, const std::string& pilotId, bool isMs) {
        if (hull.empty() || (hull.size() >= 3 && hull[0] == 'M' && hull[1] == 'P' && hull[2] == '_')) {
            auto it = g_spawnedHullByPilotId.find(ToLowerAscii(pilotId));
            if (it != g_spawnedHullByPilotId.end()) {
                hull = it->second;
            } else if (isMs) {
                hull = "mothership";
            } else {
                hull.clear();
            }
        }
    };
    for (auto& p : fp.pilots) {
        fix(p.shipHull, p.pilotId, p.isMothershipPilot);
        if (p.isMothershipPilot && !p.shipHull.empty() &&
            !(p.shipHull.size() >= 3 && p.shipHull[0] == 'M' && p.shipHull[1] == 'P' && p.shipHull[2] == '_')) {
            fp.mothershipHull = p.shipHull;
        }
    }
    if (fp.mothershipHull.empty() ||
        (fp.mothershipHull.size() >= 3 && fp.mothershipHull[0] == 'M' && fp.mothershipHull[1] == 'P' && fp.mothershipHull[2] == '_')) {
        fp.mothershipHull = "mothership";
    }
}

void AbortActiveContract(const char* reason) {
    std::string contractId;
    std::wstring savePath;
    CoopCampaignSave saveSnap{};
    bool wasHost = true;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        contractId = g_activeContractId;
        savePath = g_activeSavePath;
        wasHost = g_activeIsHostSide;
        if (wasHost && !g_activeSave.activeContractId.empty()) {
            g_activeSave.lastSyncedRevision = (std::max)(g_activeSave.lastSyncedRevision, g_activeSave.revision);
            g_activeSave.activeContractId.clear();
            ++g_activeSave.revision;
        }
        saveSnap = g_activeSave;
        g_phase = ContractPhase::Idle;
        g_expectedEnemyNetIds.clear();
        g_currentWaveIndex = 0;
        g_pendingRemoteWaves.clear();
        g_sawLiveEnemyInContract = false;
        g_sawLiveMothershipInContract = false;
        g_sawP1MsAlive = false;
        g_sawP2MsAlive = false;
        g_lastReportedClientCredits = -1;
        g_lastSentClientCredits = -1;
    }
    g_contractLevelLoaded.store(false, std::memory_order_release);
    InvalidateLobbySummaryCache();

    MP_LOG_ERROR("[CAMPAIGN] Aborting contract '%s': %s",
                 contractId.c_str(), reason ? reason : "unknown");
    if (wasHost) {
        if (!savePath.empty() && saveSnap.revision > 0) {
            SaveCoopCampaignToFile(savePath, saveSnap);
        }
        if (MpSession::IsHostSyncActive()) {
            if (saveSnap.revision > 0) {
                BroadcastSaveToClient(saveSnap);
            }
            MpSession::SendCampaignContractResult(false, saveSnap.revision, 0, contractId.c_str());
        }
    }
}

bool SpawnReinforcementWave(const ContractDefinition& contract, size_t waveIdx, bool isHostSide = true);

void SpawnActiveContractEntities() {
    std::string contractId;
    CoopCampaignSave saveSnap;
    bool isHostSide = true;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        contractId = g_activeContractId;
        saveSnap = g_activeSave;
        isHostSide = g_activeIsHostSide;
    }
    const ContractDefinition* contract = FindContractById(contractId);
    if (!contract) {
        AbortActiveContract("unknown contract definition");
        return;
    }

    std::unordered_map<std::string, std::string> localHulls;
    std::vector<uint32_t> expectedEnemies;
    FleetTransfer::ClearRuntimeHullTemplates();

    std::string lua;
    lua += "if MP_CONTRACT_TAG == \"" + EscapeLuaString(contract->levelName) + "\" then\n";
    lua += "  local pTeam = CreateTeam(PLAYER_TEAM);\n";
    lua += "  local pGrp  = pTeam:CreateGroup(PLAYER_GROUP);\n";
    lua += "  local aTeam = CreateTeam(\"MP_Ally_Team\");\n";
    lua += "  local aGrp  = aTeam:CreateGroup(\"MP_Ally_Group\");\n";
    lua += "  local eTeam = CreateTeam(\"MP_Enemy_Team\");\n";
    lua += "  local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\");\n";
    bool emittedAny = false;

    auto emitFleetLua = [&](const FleetProfile& fleet, const char* grpVar, bool isP1, uint32_t baseNetId) {
        const std::string msHull = fleet.mothershipHull.empty() ? "mothership" : fleet.mothershipHull;
        std::string msPilot = isP1 ? "Hero" : "BasePilot";
        for (const auto& p : fleet.pilots) {
            if (p.isMothershipPilot && !p.pilotId.empty()) {
                msPilot = p.pilotId;
                break;
            }
        }
        localHulls[ToLowerAscii(msPilot)] = msHull;
        char msTag[32] = {};
        std::snprintf(msTag, sizeof(msTag), "MP_%u", baseNetId);
        FleetTransfer::RegisterRuntimeHullTemplate(msTag, msHull.c_str());

        if (!FindCarcassByExactNameSEH(msTag)) {
            emittedAny = true;
            const float baseX = isP1 ? -140.0f : 140.0f;
            const float baseZ = -220.0f;
            char seg[1024] = {};
            std::snprintf(
                seg, sizeof(seg),
                "  local ms_%u = CreateCarcass(\"%s\", Vector3(%.1f, 0, %.1f), Vector3(0, 0, 1));\n"
                "  if ms_%u and ms_%u.SetName then\n"
                "    ms_%u:SetName(\"MP_%u\");\n"
                "    local mpl_%u = CreatePilot(\"%s\");\n"
                "    if mpl_%u then ms_%u:AssignPilot(mpl_%u); end\n"
                "    local mfl_%u = %s:CreateFlight(%s);\n"
                "    if mfl_%u then mfl_%u:AddShip(ms_%u); end\n",
                baseNetId, EscapeLuaString(msHull).c_str(), baseX, baseZ,
                baseNetId, baseNetId, baseNetId, baseNetId,
                baseNetId, EscapeLuaString(msPilot).c_str(),
                baseNetId, baseNetId, baseNetId,
                baseNetId, grpVar, isP1 ? "PLAYER_MOTHERSHIP" : "\"MP_2001_MS\"",
                baseNetId, baseNetId, baseNetId);
            lua += seg;

            for (const auto& item : fleet.mothershipCargo) {
                if (item.name.empty() || item.count <= 0) continue;
                char cseg[256] = {};
                std::snprintf(cseg, sizeof(cseg),
                              "    ms_%u:%s(\"%s\", %d);\n",
                              baseNetId,
                              item.isShip ? "AddShipToInventory" : "AddModuleToInventory",
                              EscapeLuaString(item.name).c_str(),
                              item.count);
                lua += cseg;
            }
            lua += "  end\n";
        }

        const float baseX = isP1 ? -140.0f : 140.0f;
        const float baseZ = -220.0f;
        uint32_t nextId = baseNetId + 1u;
        int fIdx = 0;
        for (const auto& p : fleet.pilots) {
            if (p.isMothershipPilot || p.dead || p.pilotId.empty()) continue;
            if (p.shipHull.empty()) {
                MP_LOG_INFO("[CAMPAIGN] Pilot '%s' has no assigned hull; skipping contract spawn (grounded)",
                            p.pilotId.c_str());
                continue;
            }
            const std::string& hull = p.shipHull;
            localHulls[ToLowerAscii(p.pilotId)] = hull;
            char fTag[32] = {};
            std::snprintf(fTag, sizeof(fTag), "MP_%u", nextId);
            FleetTransfer::RegisterRuntimeHullTemplate(fTag, hull.c_str());
            if (!FindCarcassByExactNameSEH(fTag)) {
                emittedAny = true;
                const float fx = baseX + (fIdx % 2 == 0 ? -45.0f : 45.0f);
                const float fz = baseZ + 65.0f + static_cast<float>(fIdx / 2) * 35.0f;
                char fseg[768] = {};
                std::snprintf(
                    fseg, sizeof(fseg),
                    "  local fs_%u = CreateCarcass(\"%s\", Vector3(%.1f, 0, %.1f), Vector3(0, 0, 1));\n"
                    "  if fs_%u and fs_%u.SetName then\n"
                    "    fs_%u:SetName(\"MP_%u\");\n"
                    "    local fpl_%u = CreatePilot(\"%s\");\n"
                    "    if fpl_%u then fs_%u:AssignPilot(fpl_%u); end\n"
                    "    local ffl_%u = %s:CreateFlight(\"MP_FLT_%u\");\n"
                    "    if ffl_%u then ffl_%u:AddShip(fs_%u); end\n"
                    "  end\n",
                    nextId, EscapeLuaString(hull).c_str(), fx, fz,
                    nextId, nextId, nextId, nextId,
                    nextId, EscapeLuaString(p.pilotId).c_str(),
                    nextId, nextId, nextId,
                    nextId, grpVar, nextId,
                    nextId, nextId, nextId);
                lua += fseg;
            }
            ++nextId;
            ++fIdx;
        }
    };

    emitFleetLua(saveSnap.player1Fleet, "pGrp", true,  1001u);
    emitFleetLua(saveSnap.player2Fleet, "aGrp", false, 2001u);

    for (const auto& e : contract->enemies) {
        expectedEnemies.push_back(e.netId);
        char eTag[32] = {};
        std::snprintf(eTag, sizeof(eTag), "MP_%u", e.netId);
        FleetTransfer::RegisterRuntimeHullTemplate(eTag, e.hull);
        if (!FindCarcassByExactNameSEH(eTag)) {
            emittedAny = true;
            char eseg[512] = {};
            std::snprintf(
                eseg, sizeof(eseg),
                "  local es_%u = CreateCarcass(\"%s\", Vector3(%.1f, %.1f, %.1f), Vector3(0, 0, -1));\n"
                "  if es_%u and es_%u.SetName then\n"
                "    es_%u:SetName(\"MP_%u\");\n"
                "    local epl_%u = CreatePilot(\"%s\");\n"
                "    if epl_%u then es_%u:AssignPilot(epl_%u); end\n"
                "    local efl_%u = eGrp:CreateFlight(\"MP_EN_%u\");\n"
                "    if efl_%u then efl_%u:AddShip(es_%u); end\n"
                "  end\n",
                e.netId, EscapeLuaString(e.hull).c_str(), e.x, e.y, e.z,
                e.netId, e.netId, e.netId, e.netId,
                e.netId, EscapeLuaString(e.pilotId).c_str(),
                e.netId, e.netId, e.netId,
                e.netId, e.netId,
                e.netId, e.netId, e.netId);
            lua += eseg;
        }
    }

    lua += "end\n";

    if (emittedAny && !MpHooks::RunLuaString(lua.c_str())) {
        MP_LOG_ERROR("[CAMPAIGN] Failed to run Lua spawn script for '%s'", contract->contractId.c_str());
        return;
    }

    void* ms1 = FindCarcassByExactNameSEH("MP_1001");
    if (!ms1) {
        return;
    }

    for (uint32_t netId : expectedEnemies) {
        char tag[32] = {};
        std::snprintf(tag, sizeof(tag), "MP_%u", netId);
        void* e = FindCarcassByExactNameSEH(tag);
        if (!e || !IsCarcassAliveAndNotDyingSEH(e)) {
            MP_LOG_ERROR("[CAMPAIGN] Contract '%s' enemy '%s' missing or invalid after spawn",
                         contract->contractId.c_str(), tag);
            AbortActiveContract("expected enemy failed to spawn");
            return;
        }
    }

    const int32_t localCredits = isHostSide ? saveSnap.player1Fleet.credits : saveSnap.player2Fleet.credits;
    WriteLocalPlayerCreditsSEH(localCredits);
    MpHooks::SetPlayerCreditsNative(static_cast<uint32_t>(std::max(0, localCredits)));
    if (!isHostSide && localCredits >= 0) {
        MpSession::SendCampaignClientCredits(localCredits);
    }

    auto applyFleet = [](const FleetProfile& fleet) {
        for (const auto& p : fleet.pilots) {
            if (p.dead || p.pilotId.empty()) continue;
            void* pilot = nullptr;
            void* ship = FindShipAndPilotByIdSEH(p.pilotId.c_str(), &pilot);
            if (pilot) {
                FleetTransfer::ApplyPilotProfileToLiveShip(pilot, ship, p);
            }
        }
    };
    applyFleet(saveSnap.player1Fleet);
    applyFleet(saveSnap.player2Fleet);

    void* ms2 = FindCarcassByExactNameSEH("MP_2001");
    if (!ms2) {
        return;
    }
    FleetTransfer::ApplyModulesToLiveShip(ms1, saveSnap.player1Fleet.mothershipModules);
    FleetTransfer::ApplyModulesToLiveShip(ms2, saveSnap.player2Fleet.mothershipModules);
    const bool p1MsAlive = IsCarcassAliveAndNotDyingSEH(ms1);
    const bool p2MsAlive = IsCarcassAliveAndNotDyingSEH(ms2);
    const bool sawMs = p1MsAlive || p2MsAlive;
    const ULONGLONG now = GetTickCount64();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_spawnedHullByPilotId = std::move(localHulls);
        g_expectedEnemyNetIds = std::move(expectedEnemies);
        g_sawLiveEnemyInContract = !g_expectedEnemyNetIds.empty();
        g_sawLiveMothershipInContract = sawMs;
        g_sawP1MsAlive = p1MsAlive;
        g_sawP2MsAlive = p2MsAlive;
        if (!isHostSide) {
            g_lastSentClientCredits = localCredits;
        }
        g_phase = ContractPhase::Active;
        g_phaseStartedMs = now;
        g_lastCheckMs = now;
    }
    MP_LOG_INFO("[CAMPAIGN] Contract '%s' ACTIVE (rev=%u, P1_Cr=%d, P2_Cr=%d, enemies=%zu, waves=%zu)",
                contract->contractId.c_str(), saveSnap.revision,
                saveSnap.player1Fleet.credits, saveSnap.player2Fleet.credits,
                contract->enemies.size(), GetContractTotalWaveCount(*contract));

    std::string radioLua;
    radioLua += "if not MP_PlayDialog then\n"
                "  mp_dlg_queue = {}; mp_dlg_idx = 0;\n"
                "  function MP_DialogNext()\n"
                "    mp_dlg_idx = mp_dlg_idx + 1;\n"
                "    local item = mp_dlg_queue[mp_dlg_idx];\n"
                "    if item and item[1] then item[1]:Message(item[2], item[3], \"MP_DialogNext\"); end\n"
                "  end\n"
                "  function MP_PlayDialog(lines) mp_dlg_queue = lines or {}; mp_dlg_idx = 0; MP_DialogNext(); end\n"
                "end\n";
    radioLua += "if AddQuest then AddQuest(\"mp_q_contract_w0\", \"" +
                EscapeLuaString(contract->title) + "\", \"" +
                EscapeLuaString(contract->briefing) + "\", QUEST_PROCESS) end\n";
    if (!contract->openingRadio.empty()) {
        radioLua += "if MP_PlayDialog then\n  local q = {}; local qn = 0;\n";
        for (size_t i = 0; i < contract->openingRadio.size(); ++i) {
            const auto& r = contract->openingRadio[i];
            const char* spk = (r.speakerPilotId && r.speakerPilotId[0]) ? r.speakerPilotId : "BasePilot";
            const char* msg = r.message ? r.message : "";
            const int32_t dur = (r.durationSec > 0) ? r.durationSec : 5;
            MP_LOG_INFO("[CAMPAIGN-RADIO] [%s] %s", spk, msg);
            char rseg[512] = {};
            std::snprintf(rseg, sizeof(rseg),
                          "  local rp_%zu = CreatePilot(\"%s\");\n"
                          "  if rp_%zu then qn = qn + 1; q[qn] = { rp_%zu, \"%s\", %d }; end\n",
                          i, EscapeLuaString(spk).c_str(),
                          i, i, EscapeLuaString(msg).c_str(), dur);
            radioLua += rseg;
        }
        radioLua += "  if qn > 0 then MP_PlayDialog(q); end\nend\n";
    }
    const std::string luaCp1250 = Utf8ToCp1250(radioLua);
    MpHooks::RunLuaString(luaCp1250.c_str());

    if (!isHostSide) {
        std::vector<PendingRemoteWave> queued;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            auto it = g_pendingRemoteWaves.begin();
            while (it != g_pendingRemoteWaves.end()) {
                if (EqualsIgnoreCaseStr(it->contractId, contract->contractId)) {
                    queued.push_back(std::move(*it));
                    it = g_pendingRemoteWaves.erase(it);
                } else {
                    ++it;
                }
            }
        }
        std::sort(queued.begin(), queued.end(), [](const PendingRemoteWave& a, const PendingRemoteWave& b) {
            return a.waveIndex < b.waveIndex;
        });
        for (const auto& w : queued) {
            SpawnReinforcementWave(*contract, w.waveIndex, false);
        }
    }
}

void EmitContractQuestState(size_t waveIdx, const char* questState) {
    char lua[192] = {};
    std::snprintf(lua, sizeof(lua),
                  "if SetQuestState then SetQuestState(\"mp_q_contract_w%zu\", %s) end\n",
                  waveIdx, questState);
    MpHooks::RunLuaString(lua);
}

bool SpawnReinforcementWave(const ContractDefinition& contract, size_t waveIdx, bool isHostSide) {
    if (waveIdx == 0 || waveIdx > contract.reinforcementWaves.size()) return false;
    if (!isHostSide) {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (waveIdx <= g_currentWaveIndex) {
            return true;
        }
    }
    const ContractWaveSpec& wave = contract.reinforcementWaves[waveIdx - 1u];
    std::vector<uint32_t> newNetIds;
    std::string lua;
    lua += "if MP_CONTRACT_TAG == \"" + EscapeLuaString(contract.levelName) + "\" then\n";
    lua += "  local eTeam = CreateTeam(\"MP_Enemy_Team\");\n";
    lua += "  local eGrp  = eTeam:CreateGroup(\"MP_Enemy_Group\");\n";
    for (const auto& e : wave.enemies) {
        newNetIds.push_back(e.netId);
        char eTag[32] = {};
        std::snprintf(eTag, sizeof(eTag), "MP_%u", e.netId);
        FleetTransfer::RegisterRuntimeHullTemplate(eTag, e.hull);
        if (!FindCarcassByExactNameSEH(eTag)) {
            char eseg[512] = {};
            std::snprintf(
                eseg, sizeof(eseg),
                "  local es_%u = CreateCarcass(\"%s\", Vector3(%.1f, %.1f, %.1f), Vector3(0, 0, -1));\n"
                "  if es_%u and es_%u.SetName then\n"
                "    es_%u:SetName(\"MP_%u\");\n"
                "    local epl_%u = CreatePilot(\"%s\");\n"
                "    if epl_%u then es_%u:AssignPilot(epl_%u); end\n"
                "    local efl_%u = eGrp:CreateFlight(\"MP_EN_%u\");\n"
                "    if efl_%u then efl_%u:AddShip(es_%u); end\n"
                "  end\n",
                e.netId, EscapeLuaString(e.hull).c_str(), e.x, e.y, e.z,
                e.netId, e.netId, e.netId, e.netId,
                e.netId, EscapeLuaString(e.pilotId).c_str(),
                e.netId, e.netId, e.netId,
                e.netId, e.netId,
                e.netId, e.netId, e.netId);
            lua += eseg;
        }
    }
    lua += "end\n";

    if (!MpHooks::RunLuaString(lua.c_str())) {
        if (isHostSide) {
            AbortActiveContract("reinforcement wave Lua failed");
        } else {
            MP_LOG_ERROR("[CAMPAIGN] Client reinforcement wave %zu Lua failed for '%s'",
                         waveIdx, contract.contractId.c_str());
        }
        return false;
    }

    for (uint32_t netId : newNetIds) {
        char tag[32] = {};
        std::snprintf(tag, sizeof(tag), "MP_%u", netId);
        void* e = FindCarcassByExactNameSEH(tag);
        if (!e || !IsCarcassAliveAndNotDyingSEH(e)) {
            MP_LOG_ERROR("[CAMPAIGN] Reinforcement wave enemy '%s' missing after spawn", tag);
            if (isHostSide) {
                AbortActiveContract("reinforcement wave enemy failed to spawn");
                return false;
            }
        }
    }

    const size_t prevWave = waveIdx - 1u;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_expectedEnemyNetIds = std::move(newNetIds);
        g_currentWaveIndex = waveIdx;
        g_sawLiveEnemyInContract = true;
    }

    std::string rlua;
    char qbuf[512] = {};
    std::snprintf(qbuf, sizeof(qbuf),
                  "if SetQuestState then SetQuestState(\"mp_q_contract_w%zu\", QUEST_DONE) end\n"
                  "if AddQuest then AddQuest(\"mp_q_contract_w%zu\", \"%s\", \"%s\", QUEST_PROCESS) end\n",
                  prevWave, waveIdx,
                  EscapeLuaString(wave.questTitle ? wave.questTitle : "").c_str(),
                  EscapeLuaString(wave.questDesc ? wave.questDesc : "").c_str());
    rlua += qbuf;
    if (!wave.onTriggerRadio.empty()) {
        rlua += "if MP_PlayDialog then\n  local q = {}; local qn = 0;\n";
        for (size_t i = 0; i < wave.onTriggerRadio.size(); ++i) {
            const auto& r = wave.onTriggerRadio[i];
            const char* spk = (r.speakerPilotId && r.speakerPilotId[0]) ? r.speakerPilotId : "BasePilot";
            const char* msg = r.message ? r.message : "";
            const int32_t dur = (r.durationSec > 0) ? r.durationSec : 5;
            MP_LOG_INFO("[CAMPAIGN-RADIO] [%s] %s", spk, msg);
            char rseg[512] = {};
            std::snprintf(rseg, sizeof(rseg),
                          "  local wp_%zu = CreatePilot(\"%s\");\n"
                          "  if wp_%zu then qn = qn + 1; q[qn] = { wp_%zu, \"%s\", %d }; end\n",
                          i, EscapeLuaString(spk).c_str(),
                          i, i, EscapeLuaString(msg).c_str(), dur);
            rlua += rseg;
        }
        rlua += "  if qn > 0 then MP_PlayDialog(q); end\nend\n";
    }
    const std::string rluaCp1250 = Utf8ToCp1250(rlua);
    MpHooks::RunLuaString(rluaCp1250.c_str());

    if (isHostSide && MpSession::IsHostSyncActive()) {
        MpSession::SendCampaignSpawnWave(contract.contractId.c_str(), static_cast<uint32_t>(waveIdx));
    }

    MP_LOG_INFO("[CAMPAIGN] Contract '%s' reinforcement wave %zu/%zu ACTIVE (%zu enemies)",
                contract.contractId.c_str(), waveIdx + 1u, GetContractTotalWaveCount(contract),
                wave.enemies.size());
    return true;
}

bool IsAutomatedTestMode() {
    char b1[16] = {};
    char b2[16] = {};
    char b3[16] = {};
    return (GetEnvironmentVariableA("SW_MP_CAMPAIGN_MVP_TEST", b1, sizeof(b1)) > 0 && b1[0] != '\0') ||
           (GetEnvironmentVariableA("SW_MP_STEP4_TEST", b2, sizeof(b2)) > 0 && b2[0] != '\0') ||
           (GetEnvironmentVariableA("SW_MP_WAVE_TEST", b3, sizeof(b3)) > 0 && b3[0] != '\0');
}

void CompleteActiveContractVictory() {
    std::string contractId;
    std::wstring savePath;
    CoopCampaignSave saveSnap;
    int32_t clientCr = -1;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_phase != ContractPhase::Active) return;
        contractId = g_activeContractId;
        savePath = g_activeSavePath;
        saveSnap = g_activeSave;
        clientCr = g_lastReportedClientCredits;
    }
    const ContractDefinition* contract = FindContractById(contractId);
    if (!contract) return;

    const auto driftingPods = EscapePodHooks::GetActiveDriftingPods();

    void* ms1 = FindCarcassByExactNameSEH("MP_1001");
    void* ms2 = FindCarcassByExactNameSEH("MP_2001");

    FleetProfile expP1{};
    FleetProfile expP2{};
    const bool ok1 = FleetTransfer::ExportSideFleet("Player", ms1, expP1);
    const bool ok2 = FleetTransfer::ExportSideFleet("MP_Ally_Team", ms2, expP2);
    if (clientCr >= 0) {
        expP2.credits = clientCr;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (ok1) RestoreKnownXmlHulls(expP1);
        if (ok2) RestoreKnownXmlHulls(expP2);
    }

    const bool isDebtContract = (contract->kind == ContractKind::DebtRepayment);
    LoanResolutionSummary loanRes{};
    ApplyContractVictory(saveSnap, contract->contractId, contract->rewardCreditsTotal,
                         ok1 ? &expP1 : nullptr, (ok2 || clientCr >= 0) ? &expP2 : nullptr,
                         isDebtContract, &loanRes);
    saveSnap.lastSyncedRevision = saveSnap.revision;

    if (!savePath.empty()) {
        SaveCoopCampaignToFile(savePath, saveSnap);
    }
    InvalidateLobbySummaryCache();
    MpSession::MarkCampaignContractFinished();
    EscapePodHooks::ResetState();

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_activeSave = saveSnap;
        g_phase = ContractPhase::Completed;
    }

    WriteLocalPlayerCreditsSEH(saveSnap.player1Fleet.credits);
    MpHooks::SetPlayerCreditsNative(static_cast<uint32_t>(std::max(0, saveSnap.player1Fleet.credits)));

    const int32_t half1 = contract->rewardCreditsTotal / 2;
    const int32_t half2 = contract->rewardCreditsTotal - half1;
    MP_LOG_INFO("[CAMPAIGN] Contract '%s' VICTORY! Saved rev=%u (P1=%d Cr [+%d], P2=%d Cr [+%d], autoRescuedPods=%zu, debtCleared=%d, loansReturned=%u, loansLost=%u)",
                contract->contractId.c_str(), saveSnap.revision,
                saveSnap.player1Fleet.credits, half1,
                saveSnap.player2Fleet.credits, half2,
                driftingPods.size(), isDebtContract ? 1 : 0,
                loanRes.returnedCount, loanRes.lostCount);

    if (MpSession::IsHostSyncActive()) {
        BroadcastSaveToClient(saveSnap);
        MpSession::SendCampaignContractResult(true, saveSnap.revision, half2, contract->contractId.c_str());
    }

    if (!IsAutomatedTestMode()) {
        char lua[512] = {};
        if (isDebtContract) {
            std::snprintf(
                lua, sizeof(lua),
                "if ShowMsgBox then ShowMsgBox(\"DLUG SPLACONY\", "
                "\"%s ukonczony!|Dlug wyzerowany, zwrot za amunicje: P1 +%d Cr, P2 +%d Cr.|Zapis: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
                EscapeLuaString(contract->title).c_str(), half1, half2, saveSnap.revision);
        } else if (half1 == half2) {
            std::snprintf(
                lua, sizeof(lua),
                "if ShowMsgBox then ShowMsgBox(\"KONTRAKT WYKONANY\", "
                "\"%s ukonczony!|Nagroda: +%d Cr dla kazdego gracza.|Zapis kampanii: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
                EscapeLuaString(contract->title).c_str(), half1, saveSnap.revision);
        } else {
            std::snprintf(
                lua, sizeof(lua),
                "if ShowMsgBox then ShowMsgBox(\"KONTRAKT WYKONANY\", "
                "\"%s ukonczony!|Nagroda: P1 +%d Cr, P2 +%d Cr.|Zapis kampanii: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
                EscapeLuaString(contract->title).c_str(), half1, half2, saveSnap.revision);
        }
        const std::string luaCp1250 = Utf8ToCp1250(lua);
        MpHooks::RunLuaString(luaCp1250.c_str());
    }
}

void CompleteActiveContractDefeat(bool p1BaseDestroyed, bool p2BaseDestroyed, bool isRetreat) {
    std::string contractId;
    std::wstring savePath;
    CoopCampaignSave saveSnap;
    int32_t clientCr = -1;
    size_t waveIdx = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_phase != ContractPhase::Active) return;
        contractId = g_activeContractId;
        savePath = g_activeSavePath;
        saveSnap = g_activeSave;
        clientCr = g_lastReportedClientCredits;
        waveIdx = g_currentWaveIndex;
    }
    EmitContractQuestState(waveIdx, "QUEST_FAILED");

    const auto livePods = EscapePodHooks::GetActiveDriftingPods();
    ContractDefeatInput input{};
    input.contractId = contractId;
    input.player1BaseDestroyed = p1BaseDestroyed;
    input.player2BaseDestroyed = p2BaseDestroyed;
    input.isRetreat = isRetreat;
    for (const auto& pod : livePods) {
        input.driftingPods.push_back(DriftingPodRecord{ pod.ownerTeam, pod.pilotId });
    }
    auto addDyingFightersAsLostPods = [&](const FleetProfile& fleet, uint8_t team) {
        for (const auto& p : fleet.pilots) {
            if (p.dead || p.isMothershipPilot || p.pilotId.empty()) continue;
            bool alreadyListed = false;
            for (const auto& rec : input.driftingPods) {
                if (rec.ownerTeam == team && EqualsIgnoreCase(rec.pilotId.c_str(), p.pilotId.c_str())) {
                    alreadyListed = true;
                    break;
                }
            }
            if (alreadyListed) continue;
            void* ship = FindShipAndPilotByIdSEH(p.pilotId.c_str(), nullptr);
            if (ship && !IsCarcassAliveAndNotDyingSEH(ship)) {
                input.driftingPods.push_back(DriftingPodRecord{ team, p.pilotId });
                MP_LOG_INFO("[CAMPAIGN] Pilot '%s' (team %u) fighter dying on defeat -> counted as lost pod",
                            p.pilotId.c_str(), static_cast<unsigned>(team));
            }
        }
    };
    addDyingFightersAsLostPods(saveSnap.player1Fleet, 1u);
    addDyingFightersAsLostPods(saveSnap.player2Fleet, 2u);

    void* ms1 = FindCarcassByExactNameSEH("MP_1001");
    void* ms2 = FindCarcassByExactNameSEH("MP_2001");
    FleetProfile expP1{};
    FleetProfile expP2{};
    const bool ok1 = FleetTransfer::ExportSideFleet("Player", ms1, expP1);
    const bool ok2 = FleetTransfer::ExportSideFleet("MP_Ally_Team", ms2, expP2);
    if (clientCr >= 0) {
        expP2.credits = clientCr;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (ok1) RestoreKnownXmlHulls(expP1);
        if (ok2) RestoreKnownXmlHulls(expP2);
    }

    const ContractDefeatSummary summary = ApplyContractDefeat(
        saveSnap, input, ok1 ? &expP1 : nullptr, (ok2 || clientCr >= 0) ? &expP2 : nullptr);
    saveSnap.lastSyncedRevision = saveSnap.revision;

    if (!savePath.empty()) {
        SaveCoopCampaignToFile(savePath, saveSnap);
    }
    InvalidateLobbySummaryCache();
    MpSession::MarkCampaignContractFinished();
    EscapePodHooks::ResetState();

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_activeSave = saveSnap;
        g_phase = ContractPhase::Completed;
    }

    WriteLocalPlayerCreditsSEH(saveSnap.player1Fleet.credits);
    MpHooks::SetPlayerCreditsNative(static_cast<uint32_t>(std::max(0, saveSnap.player1Fleet.credits)));

    const ContractDefinition* contract = FindContractById(contractId);
    const std::string title = contract ? contract->title : contractId;
    MP_LOG_INFO("[CAMPAIGN] Contract '%s' %s! Saved rev=%u (p1Lost=%d p2Lost=%d rebuild=%d/%d debt=%d/%d lostPods=%d loansReturned=%u loansLost=%u)",
                contractId.c_str(), isRetreat ? "RETREAT" : "DEFEAT", saveSnap.revision,
                p1BaseDestroyed ? 1 : 0, p2BaseDestroyed ? 1 : 0,
                summary.player1RebuildCost, summary.player2RebuildCost,
                saveSnap.player1Debt, saveSnap.player2Debt,
                summary.lostPilotsCount,
                summary.loanResolution.returnedCount,
                summary.loanResolution.lostCount);

    if (MpSession::IsHostSyncActive()) {
        BroadcastSaveToClient(saveSnap);
        MpSession::SendCampaignContractResult(false, saveSnap.revision, 0, contractId.c_str());
    }

    if (!IsAutomatedTestMode()) {
        char lua[512] = {};
        std::snprintf(
            lua, sizeof(lua),
            "if ShowMsgBox then ShowMsgBox(\"%s\", "
            "\"%s nieudany.|Odbudowa: P1 %d Cr (dlug %d), P2 %d Cr (dlug %d).|Utraceni piloci: %d.|Zapis: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
            isRetreat ? "ODWROT" : "KONTRAKT PRZEGRANY",
            EscapeLuaString(title).c_str(),
            summary.player1RebuildCost, saveSnap.player1Debt,
            summary.player2RebuildCost, saveSnap.player2Debt,
            summary.lostPilotsCount, saveSnap.revision);
        const std::string luaCp1250 = Utf8ToCp1250(lua);
        MpHooks::RunLuaString(luaCp1250.c_str());
    }
}

namespace CampaignMvpTest {

enum class Mode { None = 0, Session1 = 1, Session2 = 2 };
enum class Stage {
    Inactive = 0,
    WaitInitialBoot,
    WaitContractActive,
    VerifyAndKillEnemies,
    WaitVictorySaved,
    Done,
};

Mode GetMode() {
    static int s_mode = -1;
    if (s_mode < 0) {
        char buf[16] = {};
        if (GetEnvironmentVariableA("SW_MP_CAMPAIGN_MVP_TEST", buf, sizeof(buf)) > 0) {
            if (std::strcmp(buf, "1") == 0) s_mode = 1;
            else if (std::strcmp(buf, "2") == 0) s_mode = 2;
            else s_mode = 0;
        } else {
            s_mode = 0;
        }
    }
    return static_cast<Mode>(s_mode);
}

Stage g_stage = Stage::Inactive;
ULONGLONG g_stageAtMs = 0;
std::wstring g_savePath;

void Fail(const char* reason) {
    MP_LOG_ERROR("[CAMPAIGN-MVP-E2E] RESULT: FAIL - %s", reason ? reason : "unknown");
    g_stage = Stage::Done;
    ExitProcess(1);
}

bool VectorContainsCI(const std::vector<std::string>& vec, const char* needle) {
    for (const auto& s : vec) {
        if (EqualsIgnoreCase(s.c_str(), needle)) return true;
    }
    return false;
}

void Tick() {
    const Mode mode = GetMode();
    if (mode == Mode::None) return;

    const ULONGLONG now = GetTickCount64();
    if (g_stage == Stage::Inactive) {
        g_savePath = GetDllDirectoryPath() + L"\\campaign_mvp_test.save";
        g_stage = Stage::WaitInitialBoot;
        g_stageAtMs = now;
        MP_LOG_INFO("[CAMPAIGN-MVP-E2E] Starting Session %d (save=%ls)",
                    static_cast<int>(mode), g_savePath.c_str());
    }

    if (g_stage >= Stage::VerifyAndKillEnemies && g_stage < Stage::Done &&
        MpHooks::GetCurrentPauseMode() <= 0) {
        MpHooks::ApplyRemotePause(1);
    }

    switch (g_stage) {
    case Stage::WaitInitialBoot:
        if (MpHooks::IsEmptyArenaMapLoaded() && MpHooks::IsArenaReadyForSpawn()) {
            if (mode == Mode::Session1) {
                DeleteFileW(g_savePath.c_str());
                if (!StartContract("coop_contract_01", g_savePath, true)) {
                    Fail("Session 1 failed to start coop_contract_01");
                    return;
                }
            } else {
                CoopCampaignSave existing{};
                if (!LoadCoopCampaignFromFile(g_savePath, existing)) {
                    Fail("Session 2 could not load campaign_mvp_test.save");
                    return;
                }
                if (existing.revision != 3 || !HasCompletedContract(existing, "coop_contract_01")) {
                    Fail("Session 2 save precondition failed (expected rev=3 & coop_contract_01 completed)");
                    return;
                }
                if (!StartContract("coop_contract_02", g_savePath, true)) {
                    Fail("Session 2 failed to start coop_contract_02");
                    return;
                }
            }
            g_stage = Stage::WaitContractActive;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for initial mp_arena boot");
        }
        break;

    case Stage::WaitContractActive:
        if (g_phase == ContractPhase::Active) {
            g_stage = Stage::VerifyAndKillEnemies;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for contract to become Active");
        }
        break;

    case Stage::VerifyAndKillEnemies: {
        MpHooks::ApplyRemotePause(1);
        if (mode == Mode::Session1) {
            // Grant Ace XP, passive perk, active perk, module, and P1 cargo
            void* acePilot = nullptr;
            void* aceShip = FindShipAndPilotByIdSEH("Ace", &acePilot);
            if (!acePilot || !aceShip) {
                Fail("Session 1 could not find live Ace pilot/ship on coop_contract_01");
                return;
            }
            FleetPilotProfile boost;
            boost.pilotId = "Ace";
            boost.experience = 612.0f;
            boost.mountedModules = { "lc2" };
            boost.passivePerks = { "Hard_to_Kill" };
            boost.activePerks = { "boost_1" };
            FleetTransfer::ApplyPilotProfileToLiveShip(acePilot, aceShip, boost);
            MpHooks::RunLuaString(
                "local ms = GetPlayerMotherShip and GetPlayerMotherShip() or nil\n"
                "if ms then ms:AddModuleToInventory(\"AC2\", 2) end\n");
            MP_LOG_INFO("[CAMPAIGN-MVP-E2E] Session 1: upgraded Ace (xp=612, Hard_to_Kill, boost_1, lc2) + cargo AC2x2");
        } else {
            // Verify Session 1 progress carried over LIVE into a brand-new StarWolves.exe process!
            int32_t liveCredits = 0;
            ReadLocalPlayerCreditsSEH(liveCredits);
            if (liveCredits != 20000) {
                MP_LOG_ERROR("[CAMPAIGN-MVP-E2E] liveCredits=%d expected 20000", liveCredits);
                Fail("Session 2 credits mismatch on coop_contract_02");
                return;
            }
            void* acePilot = nullptr;
            void* aceShip = FindShipAndPilotByIdSEH("Ace", &acePilot);
            if (!acePilot || !aceShip) {
                Fail("Session 2 could not find Ace on coop_contract_02");
                return;
            }
            float xp = 0.0f;
            std::vector<std::string> passive, active;
            FleetTransfer::ReadLivePilotState(acePilot, xp, passive, active);
            const bool hasPass = VectorContainsCI(passive, "Hard_to_Kill");
            const bool hasAct  = VectorContainsCI(active, "boost_1");
            const bool hasMod  = ShipHasMountedModuleSEH(aceShip, "lc2");
            void* p2Ms = FindCarcassByExactNameSEH("MP_2001");
            void* viperPilot = nullptr;
            void* viperShip = FindShipAndPilotByIdSEH("Viper", &viperPilot);

            MP_LOG_INFO("[CAMPAIGN-MVP-E2E] Session 2 live check: credits=%d Ace(xp=%.1f pass=%d act=%d mod=%d) P2Base=%d Viper=%d",
                        liveCredits, xp, hasPass ? 1 : 0, hasAct ? 1 : 0, hasMod ? 1 : 0,
                        p2Ms ? 1 : 0, viperShip ? 1 : 0);
            if (xp < 600.0f || !hasPass || !hasAct || !hasMod || !p2Ms || !viperShip) {
                Fail("Session 2 live persistence verification failed on coop_contract_02");
                return;
            }
        }

        // Eliminate all spawned contract enemies cleanly
        for (uint32_t netId : g_expectedEnemyNetIds) {
            char tag[32] = {};
            std::snprintf(tag, sizeof(tag), "MP_%u", netId);
            void* enemy = FindCarcassByExactNameSEH(tag);
            if (enemy) {
                ApplyShipDamageSEH(enemy, 99999.0f, 3u);
            }
        }
        g_stage = Stage::WaitVictorySaved;
        g_stageAtMs = now;
        break;
    }

    case Stage::WaitVictorySaved:
        if (g_phase == ContractPhase::Completed) {
            CoopCampaignSave saved{};
            if (!LoadCoopCampaignFromFile(g_savePath, saved)) {
                Fail("Could not reload campaign save after victory");
                return;
            }
            if (mode == Mode::Session1) {
                if (saved.revision != 3 || !HasCompletedContract(saved, "coop_contract_01") ||
                    saved.player1Fleet.credits != 20000 || saved.player2Fleet.credits != 20000) {
                    Fail("Session 1 final save assertions failed");
                    return;
                }
                MP_LOG_INFO("[CAMPAIGN-MVP-E2E] SESSION1 RESULT: PASS (rev=%u, P1=%d, P2=%d)",
                            saved.revision, saved.player1Fleet.credits, saved.player2Fleet.credits);
            } else {
                if (saved.revision != 5 ||
                    !HasCompletedContract(saved, "coop_contract_01") ||
                    !HasCompletedContract(saved, "coop_contract_02") ||
                    saved.player1Fleet.credits != 45000 || saved.player2Fleet.credits != 45000) {
                    Fail("Session 2 final save assertions failed");
                    return;
                }
                MP_LOG_INFO("[CAMPAIGN-MVP-E2E] SESSION2 RESULT: PASS (rev=%u, P1=%d, P2=%d)",
                            saved.revision, saved.player1Fleet.credits, saved.player2Fleet.credits);
            }
            g_stage = Stage::Done;
            ExitProcess(0);
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for contract victory save");
        }
        break;

    case Stage::Done:
    case Stage::Inactive:
    default:
        break;
    }
}

} // namespace CampaignMvpTest

namespace Step4DefeatTest {

enum class Stage {
    Inactive = 0,
    WaitInitialBoot,
    WaitC1Active,
    HitAceAndWaitPod,
    WaitAcePodAndKillMs1,
    WaitDefeatSaved,
    WaitDebtActive,
    HitCorsairAndWaitPod,
    WaitCorsairPodAndKillEnemies,
    WaitDebtVictorySaved,
    Done,
};

bool IsEnabled() {
    static int s_enabled = -1;
    if (s_enabled < 0) {
        char buf[16] = {};
        s_enabled = (GetEnvironmentVariableA("SW_MP_STEP4_TEST", buf, sizeof(buf)) > 0 &&
                     std::strcmp(buf, "1") == 0) ? 1 : 0;
    }
    return s_enabled == 1;
}

Stage g_stage = Stage::Inactive;
ULONGLONG g_stageAtMs = 0;
std::wstring g_savePath;

void Fail(const char* reason) {
    MP_LOG_ERROR("[STEP4-E2E] RESULT: FAIL - %s", reason ? reason : "unknown");
    g_stage = Stage::Done;
    ExitProcess(1);
}

bool HasDriftingPod(const char* pilotId) {
    const auto pods = EscapePodHooks::GetActiveDriftingPods();
    for (const auto& p : pods) {
        if (EqualsIgnoreCase(p.pilotId.c_str(), pilotId)) return true;
    }
    return false;
}

const FleetPilotProfile* FindPilot(const FleetProfile& fp, const char* pilotId) {
    for (const auto& p : fp.pilots) {
        if (EqualsIgnoreCase(p.pilotId.c_str(), pilotId)) return &p;
    }
    return nullptr;
}

void Tick() {
    if (!IsEnabled()) return;
    const ULONGLONG now = GetTickCount64();

    if (g_stage == Stage::Inactive) {
        g_savePath = GetDllDirectoryPath() + L"\\step4_defeat_test.save";
        DeleteFileW(g_savePath.c_str());
        CoopCampaignSave starter = CreateStarterCampaignSave("step4_e2e", "Player1", "Player2");
        starter.player1Fleet.credits = 5000;
        starter.player2Fleet.credits = 5000;
        starter.player1Fleet.mothershipModules = { "turret_bg1", "turret_bg1", "turret_bg1", "turret_bg1" };
        starter.player2Fleet.mothershipModules = { "turret_bg1", "turret_bg1", "turret_bg1", "turret_bg1" };
        starter.player1Fleet.mothershipCargo = { { "ac2", 2, false } };
        starter.player1Fleet.portStorage = { { "lc2", 1, false } };
        starter.player2Fleet.mothershipCargo = { { "vc1", 1, false } };
        starter.player2Fleet.portStorage = { { "ecm1", 1, false } };
        if (!SaveCoopCampaignToFile(g_savePath, starter)) {
            Fail("Could not write starter step4_defeat_test.save");
            return;
        }
        g_stage = Stage::WaitInitialBoot;
        g_stageAtMs = now;
        MP_LOG_INFO("[STEP4-E2E] Starting automated Step 4 test (save=%ls)", g_savePath.c_str());
    }

    if (g_stage >= Stage::HitAceAndWaitPod && g_stage < Stage::Done &&
        MpHooks::GetCurrentPauseMode() <= 0) {
        MpHooks::ApplyRemotePause(1);
    }

    switch (g_stage) {
    case Stage::WaitInitialBoot:
        if (MpHooks::IsEmptyArenaMapLoaded() && MpHooks::IsArenaReadyForSpawn()) {
            if (StartContract("coop_contract_debt", g_savePath, true)) {
                Fail("Contract availability check failed: coop_contract_debt allowed with zero debt");
                return;
            }
            if (StartContract("coop_contract_02", g_savePath, true)) {
                Fail("Contract availability check failed: coop_contract_02 allowed without prerequisite");
                return;
            }
            if (!StartContract("coop_contract_01", g_savePath, true)) {
                Fail("Failed to launch coop_contract_01");
                return;
            }
            g_stage = Stage::WaitC1Active;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for initial mp_arena boot");
        }
        break;

    case Stage::WaitC1Active: {
        ContractPhase phase;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            phase = g_phase;
        }
        if (phase == ContractPhase::Active) {
            g_stage = Stage::HitAceAndWaitPod;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for coop_contract_01 Active");
        }
        break;
    }

    case Stage::HitAceAndWaitPod: {
        MpHooks::ApplyRemotePause(1);
        void* acePilot = nullptr;
        void* aceShip = FindShipAndPilotByIdSEH("Ace", &acePilot);
        if (!aceShip) {
            Fail("Could not find Ace ship in coop_contract_01");
            return;
        }
        ApplyShipDamageSEH(aceShip, 99999.0f, 3u);
        MP_LOG_INFO("[STEP4-E2E] Hit Ace lethally; waiting for RescuePod ejection");
        g_stage = Stage::WaitAcePodAndKillMs1;
        g_stageAtMs = now;
        break;
    }

    case Stage::WaitAcePodAndKillMs1: {
        MpHooks::ApplyRemotePause(1);
        if (HasDriftingPod("Ace")) {
            void* ms1 = FindCarcassByExactNameSEH("MP_1001");
            if (!ms1) {
                Fail("Could not find MP_1001 to trigger single-base defeat");
                return;
            }
            ApplyShipDamageSEH(ms1, 99999.0f, 3u);
            MP_LOG_INFO("[STEP4-E2E] Ace pod drifting; destroyed ONLY P1 Mothership (MP_1001)");
            g_stage = Stage::WaitDefeatSaved;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for Ace drifting RescuePod");
        }
        break;
    }

    case Stage::WaitDefeatSaved: {
        ContractPhase phase;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            phase = g_phase;
        }
        if (phase == ContractPhase::Completed) {
            CoopCampaignSave saved{};
            if (!LoadCoopCampaignFromFile(g_savePath, saved)) {
                Fail("Could not reload step4_defeat_test.save after defeat");
                return;
            }
            const auto* ace = FindPilot(saved.player1Fleet, "Ace");
            const auto* cor = FindPilot(saved.player1Fleet, "Corsair");
            if (HasCompletedContract(saved, "coop_contract_01") ||
                !saved.player1Fleet.mothershipCargo.empty() ||
                saved.player1Fleet.portStorage.size() != 1 ||
                saved.player2Fleet.mothershipCargo.size() != 1 ||
                saved.player2Fleet.portStorage.size() != 1 ||
                !ace || !ace->dead || !cor || cor->dead ||
                saved.player1Fleet.credits != 0 || saved.player1Debt != 17660 || saved.player2Debt != 0) {
                MP_LOG_ERROR("[STEP4-E2E] Defeat save check failed: p1Cr=%d p1Debt=%d p2Debt=%d p1Cargo=%zu p1Port=%zu p2Cargo=%zu p2Port=%zu aceDead=%d corDead=%d",
                             saved.player1Fleet.credits, saved.player1Debt, saved.player2Debt,
                             saved.player1Fleet.mothershipCargo.size(), saved.player1Fleet.portStorage.size(),
                             saved.player2Fleet.mothershipCargo.size(), saved.player2Fleet.portStorage.size(),
                             (ace && ace->dead) ? 1 : 0, (cor && cor->dead) ? 1 : 0);
                Fail("Defeat save assertions failed");
                return;
            }
            MP_LOG_INFO("[STEP4-E2E] Defeat verified: rev=%u P1Cr=0 P1Debt=%d P2Debt=0 Ace=dead Corsair=alive P1Cargo=0 P1Port=1 P2Cargo=1",
                        saved.revision, saved.player1Debt);

            if (StartContract("coop_contract_01", g_savePath, true)) {
                Fail("Debt lock failed: coop_contract_01 was allowed while player1Debt > 0");
                return;
            }
            MP_LOG_INFO("[STEP4-E2E] Debt lock verified: coop_contract_01 blocked; launching coop_contract_debt");
            if (!StartContract("coop_contract_debt", g_savePath, true)) {
                Fail("Failed to launch coop_contract_debt");
                return;
            }
            g_stage = Stage::WaitDebtActive;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for single-base defeat save");
        }
        break;
    }

    case Stage::WaitDebtActive: {
        ContractPhase phase;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            phase = g_phase;
        }
        if (phase == ContractPhase::Active) {
            g_stage = Stage::HitCorsairAndWaitPod;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for coop_contract_debt Active");
        }
        break;
    }

    case Stage::HitCorsairAndWaitPod: {
        MpHooks::ApplyRemotePause(1);
        void* corPilot = nullptr;
        void* corShip = FindShipAndPilotByIdSEH("Corsair", &corPilot);
        if (!corShip) {
            Fail("Could not find Corsair ship in coop_contract_debt");
            return;
        }
        ApplyShipDamageSEH(corShip, 99999.0f, 3u);
        MP_LOG_INFO("[STEP4-E2E] Hit Corsair lethally; waiting for RescuePod ejection");
        g_stage = Stage::WaitCorsairPodAndKillEnemies;
        g_stageAtMs = now;
        break;
    }

    case Stage::WaitCorsairPodAndKillEnemies: {
        MpHooks::ApplyRemotePause(1);
        if (HasDriftingPod("Corsair")) {
            std::vector<uint32_t> enemies;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                enemies = g_expectedEnemyNetIds;
            }
            for (uint32_t netId : enemies) {
                char tag[32] = {};
                std::snprintf(tag, sizeof(tag), "MP_%u", netId);
                void* e = FindCarcassByExactNameSEH(tag);
                if (e) ApplyShipDamageSEH(e, 99999.0f, 3u);
            }
            MP_LOG_INFO("[STEP4-E2E] Corsair pod drifting; eliminated all %zu enemies for victory auto-rescue", enemies.size());
            g_stage = Stage::WaitDebtVictorySaved;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for Corsair drifting RescuePod");
        }
        break;
    }

    case Stage::WaitDebtVictorySaved: {
        ContractPhase phase;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            phase = g_phase;
        }
        if (phase == ContractPhase::Completed) {
            CoopCampaignSave saved{};
            if (!LoadCoopCampaignFromFile(g_savePath, saved)) {
                Fail("Could not reload step4_defeat_test.save after debt victory");
                return;
            }
            const auto* ace = FindPilot(saved.player1Fleet, "Ace");
            const auto* cor = FindPilot(saved.player1Fleet, "Corsair");
            if (saved.player1Debt != 0 || saved.player2Debt != 0 ||
                !ace || !ace->dead || !cor || cor->dead ||
                saved.player1Fleet.credits != 2000) {
                MP_LOG_ERROR("[STEP4-E2E] Debt victory check failed: p1Cr=%d p1Debt=%d p2Debt=%d aceDead=%d corDead=%d",
                             saved.player1Fleet.credits, saved.player1Debt, saved.player2Debt,
                             (ace && ace->dead) ? 1 : 0, (cor && cor->dead) ? 1 : 0);
                Fail("Debt victory assertions failed");
                return;
            }
            MP_LOG_INFO("[STEP4-E2E] RESULT: PASS (rev=%u, debt=0/0, P1Cr=2000, Ace=dead, Corsair=auto-rescued)",
                        saved.revision);
            g_stage = Stage::Done;
            ExitProcess(0);
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for debt repayment victory save");
        }
        break;
    }

    case Stage::Done:
    case Stage::Inactive:
    default:
        break;
    }
}

} // namespace Step4DefeatTest

namespace MultiWaveTest {

enum class Stage {
    Inactive = 0,
    WaitInitialBoot,
    WaitWave1Active,
    KillWave1,
    WaitWave2AndKill,
    WaitVictorySaved,
    Done,
};

int GetMode() {
    static int s_mode = -1;
    if (s_mode < 0) {
        char buf[16] = {};
        if (GetEnvironmentVariableA("SW_MP_WAVE_TEST", buf, sizeof(buf)) > 0) {
            if (std::strcmp(buf, "1") == 0) s_mode = 1;
            else if (std::strcmp(buf, "2") == 0) s_mode = 2;
            else s_mode = 0;
        } else {
            s_mode = 0;
        }
    }
    return s_mode;
}

bool IsEnabled() {
    return GetMode() != 0;
}

Stage g_stage = Stage::Inactive;
ULONGLONG g_stageAtMs = 0;
std::wstring g_savePath;

void Fail(const char* reason) {
    MP_LOG_ERROR("[MULTIWAVE-E2E] RESULT: FAIL - %s", reason ? reason : "unknown");
    g_stage = Stage::Done;
    ExitProcess(1);
}

void KillExpectedEnemies() {
    std::vector<uint32_t> enemies;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        enemies = g_expectedEnemyNetIds;
    }
    for (uint32_t netId : enemies) {
        char tag[32] = {};
        std::snprintf(tag, sizeof(tag), "MP_%u", netId);
        void* e = FindCarcassByExactNameSEH(tag);
        if (e) ApplyShipDamageSEH(e, 99999.0f, 3u);
    }
}

void Tick() {
    const int mode = GetMode();
    if (mode == 0) return;
    const ULONGLONG now = GetTickCount64();
    if (g_stage == Stage::Inactive) {
        g_savePath = GetDllDirectoryPath() + L"\\multiwave_test.save";
        g_stage = Stage::WaitInitialBoot;
        g_stageAtMs = now;
        MP_LOG_INFO("[MULTIWAVE-E2E] Starting automated multi-wave test mode=%d (save=%ls)",
                    mode, g_savePath.c_str());
    }

    switch (g_stage) {
    case Stage::WaitInitialBoot:
        if (MpHooks::IsEmptyArenaMapLoaded() && MpHooks::IsArenaReadyForSpawn()) {
            CoopCampaignSave starter = CreateStarterCampaignSave("wave_e2e", "Host", "Client");
            starter.completedContracts = { "coop_contract_01", "coop_contract_02" };
            MarkMailCompleted(starter.mailInbox, "coop_contract_01");
            MarkMailCompleted(starter.mailInbox, "coop_contract_02");
            if (!SaveCoopCampaignToFile(g_savePath, starter)) {
                Fail("Could not write starter multiwave_test.save");
                return;
            }
            if (!StartContract("coop_contract_03", g_savePath, mode == 1)) {
                Fail("Failed to launch coop_contract_03");
                return;
            }
            g_stage = Stage::WaitWave1Active;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for initial mp_arena boot");
        }
        break;

    case Stage::WaitWave1Active:
        if (g_phase == ContractPhase::Active) {
            if (mode == 2) {
                for (uint32_t netId : { 3501u, 3502u, 3503u, 3504u }) {
                    char tag[32] = {};
                    std::snprintf(tag, sizeof(tag), "MP_%u", netId);
                    void* e = FindCarcassByExactNameSEH(tag);
                    if (!e || !IsCarcassAliveAndNotDyingSEH(e)) {
                        Fail("Client Wave 1 enemy missing");
                        return;
                    }
                }
                OnRemoteCampaignSpawnWave("coop_contract_03", 1u);
                size_t curWave = 0;
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    curWave = g_currentWaveIndex;
                }
                if (curWave != 1u) {
                    Fail("Client did not advance to wave index 1");
                    return;
                }
                for (uint32_t netId : { 3511u, 3512u, 3513u, 3514u }) {
                    char tag[32] = {};
                    std::snprintf(tag, sizeof(tag), "MP_%u", netId);
                    void* e = FindCarcassByExactNameSEH(tag);
                    if (!e || !IsCarcassAliveAndNotDyingSEH(e)) {
                        Fail("Client Wave 2 enemy missing after OnRemoteCampaignSpawnWave");
                        return;
                    }
                }
                OnRemoteCampaignSpawnWave("coop_contract_03", 1u);
                OnRemoteContractResult(true, 3u, 37500, "coop_contract_03");
                if (g_phase != ContractPhase::Completed) {
                    Fail("Client did not transition to Completed on OnRemoteContractResult");
                    return;
                }
                MP_LOG_INFO("[MULTIWAVE-E2E] CLIENT RESULT: PASS (wave=2/2, phase=Completed)");
                g_stage = Stage::Done;
                ExitProcess(0);
            }
            g_stage = Stage::KillWave1;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 25000u) {
            Fail("Timed out waiting for coop_contract_03 wave 1 Active");
        }
        break;

    case Stage::KillWave1:
        MpHooks::ApplyRemotePause(1);
        KillExpectedEnemies();
        MP_LOG_INFO("[MULTIWAVE-E2E] Eliminated Wave 1; waiting for reinforcement wave 2");
        g_stage = Stage::WaitWave2AndKill;
        g_stageAtMs = now;
        break;

    case Stage::WaitWave2AndKill: {
        MpHooks::ApplyRemotePause(1);
        ContractPhase phase;
        size_t waveIdx = 0;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            phase = g_phase;
            waveIdx = g_currentWaveIndex;
        }
        if (phase == ContractPhase::Completed) {
            Fail("Contract completed prematurely after Wave 1 without spawning Wave 2");
            return;
        }
        if (phase == ContractPhase::Active && waveIdx == 1u) {
            KillExpectedEnemies();
            MP_LOG_INFO("[MULTIWAVE-E2E] Reinforcement wave 2 detected and eliminated; waiting for victory save");
            g_stage = Stage::WaitVictorySaved;
            g_stageAtMs = now;
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for reinforcement wave 2");
        }
        break;
    }

    case Stage::WaitVictorySaved:
        if (g_phase == ContractPhase::Completed) {
            CoopCampaignSave saved{};
            if (!LoadCoopCampaignFromFile(g_savePath, saved)) {
                Fail("Could not reload multiwave_test.save after victory");
                return;
            }
            if (!HasCompletedContract(saved, "coop_contract_03") ||
                !IsMailCompleted(saved.mailInbox, "coop_contract_03") ||
                saved.player1Fleet.credits != 42500 ||
                saved.player2Fleet.credits != 42500) {
                MP_LOG_ERROR("[MULTIWAVE-E2E] Save mismatch: P1=%d P2=%d done=%d mail=%d",
                             saved.player1Fleet.credits, saved.player2Fleet.credits,
                             HasCompletedContract(saved, "coop_contract_03") ? 1 : 0,
                             IsMailCompleted(saved.mailInbox, "coop_contract_03") ? 1 : 0);
                Fail("Multi-wave victory assertions failed");
                return;
            }
            MP_LOG_INFO("[MULTIWAVE-E2E] RESULT: PASS (rev=%u, P1=%d, P2=%d)",
                        saved.revision, saved.player1Fleet.credits, saved.player2Fleet.credits);
            g_stage = Stage::Done;
            ExitProcess(0);
        } else if (now - g_stageAtMs > 15000u) {
            Fail("Timed out waiting for coop_contract_03 victory save");
        }
        break;

    case Stage::Done:
    case Stage::Inactive:
    default:
        break;
    }
}

} // namespace MultiWaveTest

bool StartContractInternal(const std::string& contractId,
                           const std::wstring& savePath,
                           bool isHostSide,
                           bool allowCreateStarter) {
    const ContractDefinition* contract = FindContractById(contractId);
    if (!contract) {
        MP_LOG_ERROR("[CAMPAIGN] StartContract: unknown id '%s'", contractId.c_str());
        return false;
    }

    EnsureContractLevelFiles();
    const std::string lstPath = "DATA\\Scripts\\" + contract->levelName + "\\level.lst";
    if (!VfsFileExistsSEH(lstPath.c_str())) {
        MP_LOG_ERROR("[CAMPAIGN] VFS cannot see '%s'", lstPath.c_str());
        return false;
    }

    CoopCampaignSave save{};
    const CampaignSaveLoadResult loadRes = LoadCoopCampaignFromFileEx(savePath, save);
    if (loadRes == CampaignSaveLoadResult::NotFound) {
        if (!allowCreateStarter) {
            MP_LOG_ERROR("[CAMPAIGN] Refusing to create starter save on client for '%s' (missing %ls)",
                         contract->contractId.c_str(), savePath.c_str());
            return false;
        }
        save = CreateNewCampaignSaveForSession();
        if (!SaveCoopCampaignToFile(savePath, save)) {
            MP_LOG_ERROR("[CAMPAIGN] Failed to create starter save at %ls", savePath.c_str());
            return false;
        }
        MP_LOG_INFO("[CAMPAIGN] Created starter campaign save at %ls", savePath.c_str());
    } else if (loadRes != CampaignSaveLoadResult::Ok) {
        MP_LOG_ERROR("[CAMPAIGN] Refusing to overwrite unreadable/corrupt campaign save at %ls (err=%d)",
                     savePath.c_str(), static_cast<int>(loadRes));
        return false;
    }

    const bool hasDebt = (save.player1Debt > 0 || save.player2Debt > 0);
    if (isHostSide && !IsContractAvailable(*contract, hasDebt, save.completedContracts)) {
        if (hasDebt) {
            MP_LOG_ERROR("[CAMPAIGN] Cannot start '%s': active debt (P1=%d, P2=%d) requires 'coop_contract_debt'",
                         contract->contractId.c_str(), save.player1Debt, save.player2Debt);
        } else if (contract->kind == ContractKind::DebtRepayment) {
            MP_LOG_ERROR("[CAMPAIGN] Cannot start '%s': no active debt",
                         contract->contractId.c_str());
        } else if (!contract->prerequisiteContractId.empty() &&
                   !HasCompletedContract(save, contract->prerequisiteContractId)) {
            MP_LOG_ERROR("[CAMPAIGN] Cannot start '%s': missing prerequisite '%s'",
                         contract->contractId.c_str(), contract->prerequisiteContractId.c_str());
        } else {
            MP_LOG_ERROR("[CAMPAIGN] Cannot start '%s': contract already completed and not repeatable",
                         contract->contractId.c_str());
        }
        return false;
    }

    if (isHostSide && save.activeContractId != contract->contractId) {
        save.lastSyncedRevision = (std::max)(save.lastSyncedRevision, save.revision);
        save.activeContractId = contract->contractId;
        MarkMailAccepted(save.mailInbox, contract->contractId);
        ++save.revision;
    } else if (!isHostSide) {
        save.activeContractId = contract->contractId;
    }
    if (!SaveCoopCampaignToFile(savePath, save)) {
        MP_LOG_ERROR("[CAMPAIGN] Failed to update active_contract in %ls", savePath.c_str());
        return false;
    }

    const uint32_t rev = save.revision;
    const uint64_t hash = ComputeCampaignContentHash(save);
    if (MpSession::IsConnectedAtomic()) {
        MpSession::BeginCampaignContractSession(isHostSide);
        MpHooks::SetCoopRadarSharing(true);
    }
    if (isHostSide && MpSession::IsHostSyncActive()) {
        BroadcastSaveToClient(save);
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_activeSave = std::move(save);
        g_activeSavePath = savePath;
        g_activeContractId = contract->contractId;
        g_activeLevelName = contract->levelName;
        g_activeIsHostSide = isHostSide;
        g_phase = ContractPhase::LoadingLevel;
        g_phaseStartedMs = GetTickCount64();
        g_lastCheckMs = g_phaseStartedMs;
        g_expectedEnemyNetIds.clear();
        g_currentWaveIndex = 0;
        g_pendingRemoteWaves.clear();
        g_spawnedHullByPilotId.clear();
        g_sawLiveEnemyInContract = false;
        g_sawLiveMothershipInContract = false;
        g_sawP1MsAlive = false;
        g_sawP2MsAlive = false;
        g_lastReportedClientCredits = -1;
        g_lastSentClientCredits = -1;
    }

    EscapePodHooks::ResetState();

    if (!LoadNamedLevelSEH(contract->levelName.c_str())) {
        AbortActiveContract("LoadNamedLevelSEH failed");
        return false;
    }
    g_contractLevelLoaded.store(true, std::memory_order_release);
    InvalidateLobbySummaryCache();
    MpSession::ResetEntityTrackingForNewLevel();

    if (isHostSide && MpSession::IsHostSyncActive()) {
        MpSession::SendCampaignLaunchContract(contract->contractId.c_str(),
                                              contract->levelName.c_str(),
                                              rev, hash);
    }

    MP_LOG_INFO("[CAMPAIGN] Loading contract '%s' (%s, rev=%u)...",
                contract->contractId.c_str(), contract->levelName.c_str(), rev);
    return true;
}

} // namespace

std::wstring GetDefaultCampaignSavePath() {
    return GetDllDirectoryPath() + L"\\coop_campaign.save";
}

LobbyCampaignSummary GetLobbyCampaignSummary() {
    const std::wstring path = GetDefaultCampaignSavePath();
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    const bool exists = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr) != 0;
    std::lock_guard<std::mutex> lock(g_summaryMutex);
    if (!exists) {
        g_summaryCache = LobbyCampaignSummary{};
        g_summaryCacheValid = true;
        g_summaryWriteTime = FILETIME{};
        g_summaryFileSizeLow = 0;
        g_summaryFileSizeHigh = 0;
        return g_summaryCache;
    }
    const bool unchanged = g_summaryCacheValid &&
        g_summaryCache.loaded &&
        CompareFileTime(&attr.ftLastWriteTime, &g_summaryWriteTime) == 0 &&
        attr.nFileSizeLow == g_summaryFileSizeLow &&
        attr.nFileSizeHigh == g_summaryFileSizeHigh;
    if (unchanged) {
        return g_summaryCache;
    }
    CoopCampaignSave save{};
    LobbyCampaignSummary summary{};
    if (LoadCoopCampaignFromFileEx(path, save) == CampaignSaveLoadResult::Ok) {
        summary.loaded = true;
        summary.revision = save.revision;
        summary.p1Credits = save.player1Fleet.credits;
        summary.p2Credits = save.player2Fleet.credits;
        summary.p1Debt = save.player1Debt;
        summary.p2Debt = save.player2Debt;
        summary.completedContracts = save.completedContracts;
    }
    g_summaryCache = summary;
    g_summaryCacheValid = true;
    g_summaryWriteTime = attr.ftLastWriteTime;
    g_summaryFileSizeLow = attr.nFileSizeLow;
    g_summaryFileSizeHigh = attr.nFileSizeHigh;
    return g_summaryCache;
}

void SyncSaveToConnectedClient() {
    if (!MpSession::IsConnectedAtomic() || !MpSession::GetSnapshot().isHost) {
        return;
    }
    const std::wstring path = GetDefaultCampaignSavePath();
    CoopCampaignSave save{};
    if (!LoadOrCreateCampaignSave(path, save)) {
        return;
    }
    InvalidateLobbySummaryCache();
    BroadcastSaveToClient(save, true);
}

bool IsInContractLevel() {
    return g_contractLevelLoaded.load(std::memory_order_acquire);
}

bool IsContractActive() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_phase == ContractPhase::Active;
}

void OnReturnedToMainMenu() {
    g_contractLevelLoaded.store(false, std::memory_order_release);
    InvalidateLobbySummaryCache();
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_phase != ContractPhase::Idle) {
        g_phase = ContractPhase::Idle;
    }
    g_expectedEnemyNetIds.clear();
    g_currentWaveIndex = 0;
    g_pendingRemoteWaves.clear();
    g_spawnedHullByPilotId.clear();
    g_sawLiveEnemyInContract = false;
    g_sawLiveMothershipInContract = false;
    g_sawP1MsAlive = false;
    g_sawP2MsAlive = false;
    g_lastReportedClientCredits = -1;
    g_lastSentClientCredits = -1;
}

bool Install() {
    if (g_installed) return true;
    EnsureContractLevelFiles();
    EscapePodHooks::SetPermadeathCallback(&OnCampaignPilotPermadeath);
    g_installed = true;
    MP_LOG_INFO("[CAMPAIGN] CampaignHooks installed (%zu loose contracts ready)", GetContractCatalog().size());
    return true;
}

void Shutdown() {
    if (!g_installed) return;
    EscapePodHooks::SetPermadeathCallback(nullptr);
    FleetTransfer::ClearRuntimeHullTemplates();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_phase = ContractPhase::Idle;
    g_expectedEnemyNetIds.clear();
    g_currentWaveIndex = 0;
    g_pendingRemoteWaves.clear();
    g_spawnedHullByPilotId.clear();
    g_sawLiveEnemyInContract = false;
    g_sawLiveMothershipInContract = false;
    g_lastReportedClientCredits = -1;
    g_lastSentClientCredits = -1;
    g_pendingRemoteLaunch = PendingRemoteLaunch{};
    g_contractLevelLoaded.store(false, std::memory_order_release);
    InvalidateLobbySummaryCache();
    g_installed = false;
}

bool StartContract(const std::string& contractId, const std::wstring& savePath, bool isHostSide) {
    return StartContractInternal(contractId, savePath, isHostSide, true);
}

bool RequestRetreat() {
    bool canRetreat = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        canRetreat = (g_phase == ContractPhase::Active && g_activeIsHostSide);
    }
    if (!canRetreat) return false;
    CompleteActiveContractDefeat(false, false, true);
    return true;
}

bool LoadOrCreateCampaignSave(const std::wstring& savePath, CoopCampaignSave& outSave) {
    if (savePath.empty()) return false;
    const CampaignSaveLoadResult res = LoadCoopCampaignFromFileEx(savePath, outSave);
    if (res == CampaignSaveLoadResult::Ok) {
        return true;
    }
    if (res != CampaignSaveLoadResult::NotFound) {
        MP_LOG_ERROR("[CAMPAIGN] Refusing to overwrite unreadable/corrupt campaign save at %ls (err=%d)",
                     savePath.c_str(), static_cast<int>(res));
        return false;
    }
    CoopCampaignSave starter = CreateNewCampaignSaveForSession();
    if (!SaveCoopCampaignToFile(savePath, starter)) {
        return false;
    }
    outSave = std::move(starter);
    return true;
}

bool CommitPortCampaignSave(const std::wstring& savePath,
                            CoopCampaignSave& save,
                            uint32_t expectedBaseRevision) {
    if (savePath.empty()) return false;
    if (MpSession::IsClientSyncActive()) {
        MP_LOG_ERROR("[CAMPAIGN] Refusing CommitPortCampaignSave on client (Host owns campaign save)");
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_phase == ContractPhase::LoadingLevel ||
            g_phase == ContractPhase::SpawningFleets ||
            g_phase == ContractPhase::Active ||
            (!g_activeIsHostSide && g_phase != ContractPhase::Idle)) {
            return false;
        }
        if (!g_activeSavePath.empty() && g_activeSavePath == savePath &&
            g_activeSave.revision > 0 && g_activeSave.revision != expectedBaseRevision) {
            MP_LOG_ERROR("[CAMPAIGN] Refusing stale port save commit (baseRev=%u, activeRev=%u)",
                         expectedBaseRevision, g_activeSave.revision);
            return false;
        }
        save.lastSyncedRevision = (std::max)(save.lastSyncedRevision, save.revision);
        if (!SaveCoopCampaignIfRevisionMatches(savePath, save, expectedBaseRevision)) {
            MP_LOG_ERROR("[CAMPAIGN] Refusing port save commit due to revision mismatch or unreadable file (%ls, baseRev=%u)",
                         savePath.c_str(), expectedBaseRevision);
            return false;
        }
        g_activeSave = save;
        g_activeSavePath = savePath;
    }
    if (MpSession::IsHostSyncActive()) {
        BroadcastSaveToClient(save);
    }
    return true;
}

void Tick() {
    if (!g_installed) return;

    const ULONGLONG now = GetTickCount64();

    // 0. Pending remote launch timeout guard (client waiting for pre-launch save from Host)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_pendingRemoteLaunch.active && (now - g_pendingRemoteLaunch.requestedAtMs > 15000u)) {
            MP_LOG_ERROR("[CAMPAIGN] Timed out waiting for pre-launch save rev=%u for contract '%s'",
                         g_pendingRemoteLaunch.expectedRevision, g_pendingRemoteLaunch.contractId.c_str());
            g_pendingRemoteLaunch = PendingRemoteLaunch{};
        }
    }

    // 1. State machine for pending contract load / spawn / victory / defeat checks
    ContractPhase phase;
    bool isHostSide = true;
    ULONGLONG phaseStartedMs = 0;
    ULONGLONG lastCheckMs = 0;
    bool sawLiveEnemy = false;
    bool sawLiveMs = false;
    bool sawP1Ms = false;
    bool sawP2Ms = false;
    std::vector<uint32_t> expectedEnemies;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        phase = g_phase;
        isHostSide = g_activeIsHostSide;
        phaseStartedMs = g_phaseStartedMs;
        lastCheckMs = g_lastCheckMs;
        sawLiveEnemy = g_sawLiveEnemyInContract;
        sawLiveMs = g_sawLiveMothershipInContract;
        sawP1Ms = g_sawP1MsAlive;
        sawP2Ms = g_sawP2MsAlive;
        if (phase == ContractPhase::Active && isHostSide) {
            expectedEnemies = g_expectedEnemyNetIds;
        }
    }

    if (phase == ContractPhase::LoadingLevel) {
        if ((now - phaseStartedMs >= 1600u) && IsLuaStateAliveSEH()) {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_phase = ContractPhase::SpawningFleets;
            g_phaseStartedMs = now;
            g_lastCheckMs = 0;
        } else if (now - phaseStartedMs > 20000u) {
            AbortActiveContract("LoadingLevel timed out after 20s");
        }
    } else if (phase == ContractPhase::SpawningFleets) {
        if (now - phaseStartedMs > 15000u) {
            AbortActiveContract("SpawningFleets timed out after 15s");
        } else if (now - lastCheckMs >= 200u) {
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_lastCheckMs = now;
            }
            SpawnActiveContractEntities();
        }
    } else if (phase == ContractPhase::Active && !isHostSide) {
        if (now - lastCheckMs >= 500u) {
            int32_t lastSent = -1;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_lastCheckMs = now;
                lastSent = g_lastSentClientCredits;
            }
            int32_t curCredits = -1;
            if (ReadLocalPlayerCreditsSEH(curCredits) && curCredits >= 0 && curCredits != lastSent) {
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_lastSentClientCredits = curCredits;
                }
                MpSession::SendCampaignClientCredits(curCredits);
            }
        }
    } else if (phase == ContractPhase::Active && isHostSide) {
        if (now - lastCheckMs >= 500u) {
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_lastCheckMs = now;
            }
            if (sawLiveMs) {
                void* ms1 = FindCarcassByExactNameSEH("MP_1001");
                void* ms2 = FindCarcassByExactNameSEH("MP_2001");
                const bool p1Alive = (ms1 && IsCarcassAliveAndNotDyingSEH(ms1));
                const bool p2Alive = (ms2 && IsCarcassAliveAndNotDyingSEH(ms2));
                const bool p1Lost = sawP1Ms && !p1Alive;
                const bool p2Lost = sawP2Ms && !p2Alive;
                if (p1Lost || p2Lost) {
                    CompleteActiveContractDefeat(p1Lost, p2Lost, false);
                    return;
                }
            }
            if (sawLiveEnemy && !expectedEnemies.empty()) {
                int aliveEnemies = 0;
                for (uint32_t netId : expectedEnemies) {
                    char tag[32] = {};
                    std::snprintf(tag, sizeof(tag), "MP_%u", netId);
                    void* e = FindCarcassByExactNameSEH(tag);
                    if (e && IsCarcassAliveAndNotDyingSEH(e)) {
                        ++aliveEnemies;
                    }
                }
                if (aliveEnemies == 0) {
                    std::string activeId;
                    size_t waveIdx = 0;
                    {
                        std::lock_guard<std::mutex> lock(g_mutex);
                        activeId = g_activeContractId;
                        waveIdx = g_currentWaveIndex;
                    }
                    const ContractDefinition* contract = FindContractById(activeId);
                    if (contract && waveIdx < contract->reinforcementWaves.size()) {
                        SpawnReinforcementWave(*contract, waveIdx + 1u);
                    } else {
                        EmitContractQuestState(waveIdx, "QUEST_DONE");
                        CompleteActiveContractVictory();
                    }
                }
            }
        }
    }

    CampaignMvpTest::Tick();
    Step4DefeatTest::Tick();
    MultiWaveTest::Tick();

    static int s_hotkeysEnabled = -1;
    if (s_hotkeysEnabled < 0) {
        char buf[16] = {};
        s_hotkeysEnabled = (GetEnvironmentVariableA("SW_MP_CAMPAIGN_HOTKEYS", buf, sizeof(buf)) > 0 &&
                            std::strcmp(buf, "1") == 0) ? 1 : 0;
    }
    if (s_hotkeysEnabled == 1 &&
        CampaignMvpTest::GetMode() == CampaignMvpTest::Mode::None &&
        !Step4DefeatTest::IsEnabled() &&
        !MultiWaveTest::IsEnabled() &&
        !MpSession::IsClientSyncActive() &&
        IsGameWindowFocused()) {
        static bool s_prevF5 = false, s_prevF6 = false, s_prevF7 = false, s_prevF8 = false, s_prevF9 = false, s_prevF10 = false;
        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool f5 = ctrl && ((GetAsyncKeyState(VK_F5) & 0x8000) != 0);
        const bool f6 = ctrl && ((GetAsyncKeyState(VK_F6) & 0x8000) != 0);
        const bool f7 = ctrl && ((GetAsyncKeyState(VK_F7) & 0x8000) != 0);
        const bool f8 = ctrl && ((GetAsyncKeyState(VK_F8) & 0x8000) != 0);
        const bool f9 = ctrl && ((GetAsyncKeyState(VK_F9) & 0x8000) != 0);
        const bool f10 = ctrl && ((GetAsyncKeyState(VK_F10) & 0x8000) != 0);

        ContractPhase curPhase;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            curPhase = g_phase;
        }
        const bool canLaunch = (curPhase == ContractPhase::Idle || curPhase == ContractPhase::Completed);

        auto launchContractOrDebt = [](const char* preferredContractId) {
            const std::wstring savePath = GetDefaultCampaignSavePath();
            CoopCampaignSave cur{};
            if (LoadCoopCampaignFromFile(savePath, cur) && (cur.player1Debt > 0 || cur.player2Debt > 0)) {
                MP_LOG_INFO("[CAMPAIGN] Active debt detected on hotkey -> launching 'coop_contract_debt'");
                StartContract("coop_contract_debt", savePath, true);
                return;
            }
            StartContract(preferredContractId, savePath, true);
        };

        if (f5 && !s_prevF5 && canLaunch) {
            launchContractOrDebt("coop_contract_01");
        }
        if (f6 && !s_prevF6 && canLaunch) {
            launchContractOrDebt("coop_contract_02");
        }
        if (f7 && !s_prevF7 && curPhase == ContractPhase::Active) {
            void* ms1 = FindCarcassByExactNameSEH("MP_1001");
            FleetProfile expP1{};
            if (FleetTransfer::ExportSideFleet("Player", ms1, expP1)) {
                CoopCampaignSave saveCopy{};
                std::wstring pathCopy;
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    RestoreKnownXmlHulls(expP1);
                    g_activeSave.player1Fleet = std::move(expP1);
                    ++g_activeSave.revision;
                    g_activeSave.lastSyncedRevision = g_activeSave.revision;
                    saveCopy = g_activeSave;
                    pathCopy = g_activeSavePath;
                }
                if (SaveCoopCampaignToFile(pathCopy, saveCopy)) {
                    BroadcastSaveToClient(saveCopy);
                    MP_LOG_INFO("[CAMPAIGN] Manual save rev=%u -> %ls",
                                saveCopy.revision, pathCopy.c_str());
                }
            }
        }
        if (f8 && !s_prevF8 && curPhase == ContractPhase::Active) {
            RequestRetreat();
        }
        if (f9 && !s_prevF9 && canLaunch) {
            StartContract("coop_contract_recovery", GetDefaultCampaignSavePath(), true);
        }
        if (f10 && !s_prevF10 && canLaunch) {
            StartContract("coop_contract_debt", GetDefaultCampaignSavePath(), true);
        }
        s_prevF5 = f5;
        s_prevF6 = f6;
        s_prevF7 = f7;
        s_prevF8 = f8;
        s_prevF9 = f9;
        s_prevF10 = f10;
    }
}

void OnRemoteCampaignSaveHeader(const MsgCampaignSaveHeader& hdr) {
    const std::wstring path = GetDefaultCampaignSavePath();
    CoopCampaignSave local{};
    const bool haveLocal = LoadCoopCampaignFromFile(path, local);
    const uint32_t localRev = haveLocal ? local.revision : 0u;
    const uint32_t localSync = haveLocal ? local.lastSyncedRevision : 0u;
    const uint64_t localHash = haveLocal ? ComputeCampaignContentHash(local) : 0ull;

    const CampaignSyncDecision decision = ResolveCampaignSaveSync(
        localRev, localSync, localHash, hdr.revision, hdr.lastSyncedRevision, hdr.contentHash);

    if (haveLocal && hdr.campaignId[0] != '\0' &&
        !EqualsIgnoreCase(local.campaignId.c_str(), hdr.campaignId)) {
        MP_LOG_ERROR("[CAMPAIGN] Save header campaign_id mismatch (local='%s', remote='%s')",
                     local.campaignId.c_str(), hdr.campaignId);
        MpSession::SetLocalCampaignSyncStatus(CampaignSyncStatus::DifferentCampaign);
        MpSession::SendCampaignSaveSyncAck(CampaignSyncStatus::DifferentCampaign, localRev, localHash);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pendingRemoteSaveRev = hdr.revision;
        g_pendingRemoteSaveHash = hdr.contentHash;
    }
    MP_LOG_INFO("[CAMPAIGN] Save sync header rev=%u (local=%u lastSync=%u) -> decision=%d",
                hdr.revision, localRev, localSync, static_cast<int>(decision));
    if (decision == CampaignSyncDecision::ConflictBothChanged) {
        MP_LOG_ERROR("[CAMPAIGN] SAVE CONFLICT: both local (rev=%u) and remote (rev=%u) diverged!",
                     localRev, hdr.revision);
    }
}

void OnRemoteCampaignSaveReceived(uint32_t revision, const std::string& serializedSave) {
    CoopCampaignSave incoming{};
    if (!DeserializeCoopCampaignSave(serializedSave, incoming)) {
        MP_LOG_ERROR("[CAMPAIGN] Failed to deserialize remote campaign save (rev=%u)", revision);
        MpSession::SetLocalCampaignSyncStatus(CampaignSyncStatus::Error);
        MpSession::SendCampaignSaveSyncAck(CampaignSyncStatus::Error, 0u, 0ull);
        return;
    }
    const std::wstring path = GetDefaultCampaignSavePath();
    CoopCampaignSave local{};
    const bool haveLocal = LoadCoopCampaignFromFile(path, local);
    const uint64_t localHash = haveLocal ? ComputeCampaignContentHash(local) : 0ull;
    const uint64_t incHash = ComputeCampaignContentHash(incoming);
    if (haveLocal && !AreSameCampaignIdentity(local, incoming)) {
        MP_LOG_ERROR("[CAMPAIGN] Refusing save overwrite: different campaign identity (local='%s'/'%s', remote='%s'/'%s')",
                     local.campaignId.c_str(), local.pairKey.c_str(),
                     incoming.campaignId.c_str(), incoming.pairKey.c_str());
        MpSession::SetLocalCampaignSyncStatus(CampaignSyncStatus::DifferentCampaign);
        MpSession::SendCampaignSaveSyncAck(CampaignSyncStatus::DifferentCampaign, local.revision, localHash);
        return;
    }
    uint32_t expectedRev = 0;
    uint64_t expectedHash = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        expectedRev = g_pendingRemoteSaveRev;
        expectedHash = g_pendingRemoteSaveHash;
    }
    if (expectedRev == revision && expectedHash != 0 && incHash != expectedHash) {
        MP_LOG_ERROR("[CAMPAIGN] Remote save hash mismatch (rev=%u)", revision);
        MpSession::SetLocalCampaignSyncStatus(CampaignSyncStatus::Error);
        MpSession::SendCampaignSaveSyncAck(CampaignSyncStatus::Error, haveLocal ? local.revision : 0u, localHash);
        return;
    }
    const CampaignSyncDecision dec = ResolveCampaignSaveSync(
        haveLocal ? local.revision : 0u,
        haveLocal ? local.lastSyncedRevision : 0u,
        localHash,
        incoming.revision, incoming.lastSyncedRevision, incHash);

    bool syncedOk = false;
    uint32_t syncedRev = haveLocal ? local.revision : 0u;
    uint64_t syncedHash = localHash;
    const int32_t syncedP2Credits = incoming.player2Fleet.credits;
    CampaignSyncStatus ackStatus = CampaignSyncStatus::Error;
    if (dec == CampaignSyncDecision::UseRemoteNewer || !haveLocal) {
        incoming.lastSyncedRevision = incoming.revision;
        if (SaveCoopCampaignToFile(path, incoming)) {
            syncedRev = incoming.revision;
            syncedHash = incHash;
            syncedOk = true;
            ackStatus = CampaignSyncStatus::Synced;
            InvalidateLobbySummaryCache();
            std::lock_guard<std::mutex> lock(g_mutex);
            g_activeSave = std::move(incoming);
            g_activeSavePath = path;
            MP_LOG_INFO("[CAMPAIGN] Auto-synced remote campaign save rev=%u -> %ls", revision, path.c_str());
        } else {
            ackStatus = CampaignSyncStatus::Error;
        }
    } else if (dec == CampaignSyncDecision::Equal) {
        syncedOk = true;
        ackStatus = CampaignSyncStatus::Synced;
    } else if (dec == CampaignSyncDecision::UseLocalNewer) {
        ackStatus = CampaignSyncStatus::ClientNewer;
        MP_LOG_ERROR("[CAMPAIGN] Local save is newer than host save (local=%u, remote=%u)",
                     local.revision, incoming.revision);
    } else if (dec == CampaignSyncDecision::ConflictBothChanged) {
        ackStatus = CampaignSyncStatus::Conflict;
        MP_LOG_ERROR("[CAMPAIGN] Refusing auto-overwrite on diverged campaign save (local=%u, remote=%u)",
                     local.revision, incoming.revision);
    }

    if (syncedOk && g_contractLevelLoaded.load(std::memory_order_acquire) && syncedP2Credits >= 0) {
        WriteLocalPlayerCreditsSEH(syncedP2Credits);
        MpHooks::SetPlayerCreditsNative(static_cast<uint32_t>(syncedP2Credits));
    }
    MpSession::SetLocalCampaignSyncStatus(ackStatus);
    MpSession::SendCampaignSaveSyncAck(ackStatus, syncedRev, syncedHash);

    PendingRemoteLaunch toLaunch{};
    if (syncedOk) {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_pendingRemoteLaunch.active &&
            syncedRev == g_pendingRemoteLaunch.expectedRevision &&
            (g_pendingRemoteLaunch.expectedHash == 0 || syncedHash == g_pendingRemoteLaunch.expectedHash)) {
            toLaunch = g_pendingRemoteLaunch;
            g_pendingRemoteLaunch = PendingRemoteLaunch{};
        }
    }
    if (toLaunch.active) {
        MP_LOG_INFO("[CAMPAIGN] Pre-launch save rev=%u ready; starting remote contract '%s'",
                    syncedRev, toLaunch.contractId.c_str());
        StartContractInternal(toLaunch.contractId, path, false, false);
    }
}

void OnRemoteContractLaunch(const std::string& contractId, const std::string& levelName, uint32_t revision, uint64_t contentHash) {
    MP_LOG_INFO("[CAMPAIGN] Remote launch request: '%s' (expected rev=%u)", contractId.c_str(), revision);
    const std::wstring path = GetDefaultCampaignSavePath();
    CoopCampaignSave local{};
    if (LoadCoopCampaignFromFile(path, local) &&
        local.revision == revision &&
        (contentHash == 0 || ComputeCampaignContentHash(local) == contentHash)) {
        StartContractInternal(contractId, path, false, false);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pendingRemoteLaunch.active = true;
        g_pendingRemoteLaunch.contractId = contractId;
        g_pendingRemoteLaunch.levelName = levelName;
        g_pendingRemoteLaunch.expectedRevision = revision;
        g_pendingRemoteLaunch.expectedHash = contentHash;
        g_pendingRemoteLaunch.requestedAtMs = GetTickCount64();
    }
    MP_LOG_INFO("[CAMPAIGN] Queued remote contract '%s' awaiting synced save rev=%u",
                contractId.c_str(), revision);
}

void OnRemoteCampaignSpawnWave(const std::string& contractId, uint32_t waveIndex) {
    if (contractId.empty() || waveIndex == 0u) return;
    ContractPhase phase;
    bool isHostSide = true;
    std::string activeId;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        phase = g_phase;
        isHostSide = g_activeIsHostSide;
        activeId = g_activeContractId;
        if (isHostSide) return;
        if ((phase == ContractPhase::LoadingLevel || phase == ContractPhase::SpawningFleets) &&
            EqualsIgnoreCaseStr(activeId, contractId)) {
            const bool exists = std::any_of(
                g_pendingRemoteWaves.begin(), g_pendingRemoteWaves.end(),
                [&](const PendingRemoteWave& w) {
                    return w.waveIndex == waveIndex && EqualsIgnoreCaseStr(w.contractId, contractId);
                });
            if (!exists) {
                g_pendingRemoteWaves.push_back(PendingRemoteWave{ contractId, waveIndex });
            }
            MP_LOG_INFO("[CAMPAIGN] Queued remote reinforcement wave %u for '%s'",
                        waveIndex, contractId.c_str());
            return;
        }
    }
    if (phase == ContractPhase::Active && EqualsIgnoreCaseStr(activeId, contractId)) {
        const ContractDefinition* contract = FindContractById(contractId);
        if (contract) {
            SpawnReinforcementWave(*contract, waveIndex, false);
        }
        return;
    }
    MP_LOG_INFO("[CAMPAIGN] Ignoring remote wave %u for '%s' (phase=%d active='%s')",
                waveIndex, contractId.c_str(), static_cast<int>(phase), activeId.c_str());
}

void OnRemoteContractResult(bool victory, uint32_t newRevision, int32_t rewardEach, const std::string& contractId) {
    MP_LOG_INFO("[CAMPAIGN] Remote contract '%s' result: victory=%d rev=%u rewardP2=%d",
                contractId.c_str(), victory ? 1 : 0, newRevision, rewardEach);
    bool emitQuest = false;
    size_t waveIdx = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        emitQuest = (g_phase == ContractPhase::Active && !g_activeIsHostSide);
        waveIdx = g_currentWaveIndex;
        g_pendingRemoteWaves.clear();
        if (victory) {
            g_phase = ContractPhase::Completed;
        } else {
            g_phase = ContractPhase::Idle;
            g_pendingRemoteLaunch = PendingRemoteLaunch{};
        }
    }
    InvalidateLobbySummaryCache();
    MpSession::MarkCampaignContractFinished();
    if (emitQuest) {
        EmitContractQuestState(waveIdx, victory ? "QUEST_DONE" : "QUEST_FAILED");
        if (!IsAutomatedTestMode()) {
            const ContractDefinition* contract = FindContractById(contractId);
            const std::string title = contract ? contract->title : contractId;
            char lua[512] = {};
            if (victory) {
                std::snprintf(
                    lua, sizeof(lua),
                    "if ShowMsgBox then ShowMsgBox(\"KONTRAKT WYKONANY\", "
                    "\"%s ukonczony!|Nagroda: +%d Cr.|Zapis kampanii: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
                    EscapeLuaString(title).c_str(), rewardEach, newRevision);
            } else {
                std::snprintf(
                    lua, sizeof(lua),
                    "if ShowMsgBox then ShowMsgBox(\"KONTRAKT PRZEGRANY\", "
                    "\"%s nieudany.|Zapis kampanii: rev %u\", MP_ReturnToLobby, MP_ReturnToLobby) end\n",
                    EscapeLuaString(title).c_str(), newRevision);
            }
            const std::string luaCp1250 = Utf8ToCp1250(lua);
            MpHooks::RunLuaString(luaCp1250.c_str());
        }
    }
}

void OnRemoteClientCredits(int32_t credits) {
    if (credits < 0) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lastReportedClientCredits = credits;
}

void OnPeerDisconnected() {
    bool shouldAbort = false;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pendingRemoteLaunch = PendingRemoteLaunch{};
        g_pendingRemoteWaves.clear();
        shouldAbort = (g_phase == ContractPhase::LoadingLevel ||
                       g_phase == ContractPhase::SpawningFleets ||
                       g_phase == ContractPhase::Active);
    }
    if (shouldAbort) {
        AbortActiveContract("peer disconnected");
    }
}

} // namespace swmp::CampaignHooks
